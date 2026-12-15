param(
    [ValidateSet("All", "Core", "Rover", "Mfs", "Dpm")]
    [string]$Target = "All",
    [string]$ArduinoCli = "",
    [string]$ExportDir = "",
    [int]$Jobs = 2,
    [string]$BuildCacheRoot = "C:\ArduinoBuildCache",
    [string]$BaseRef = "",
    [switch]$Force,
    [switch]$Clean
)

$ErrorActionPreference = "Stop"
$ScriptName = Split-Path -Leaf $MyInvocation.MyCommand.Path
$ScriptVersion = "v2.0.0"
Write-Host "=== $ScriptName $ScriptVersion ==="

$TotalStopwatch = [System.Diagnostics.Stopwatch]::StartNew()
$CoreRoot = Split-Path -Parent $PSScriptRoot
$ArduinoRoot = Split-Path -Parent (Split-Path -Parent $CoreRoot)
$RoverDir = Join-Path $ArduinoRoot "RTK_Rover"
$MfsDir = Join-Path $ArduinoRoot "Magnetic_Field_Scanner"
$DpmDir = Join-Path $ArduinoRoot "Differential_Pressure_Meter"

if ([string]::IsNullOrWhiteSpace($ArduinoCli)) {
    $cmd = Get-Command "arduino-cli.exe" -ErrorAction SilentlyContinue
    if ($cmd) {
        $ArduinoCli = $cmd.Source
    } else {
        $pfCli = Join-Path $env:ProgramFiles "Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe"
        if (Test-Path $pfCli) {
            $ArduinoCli = $pfCli
        }
    }
}

if ([string]::IsNullOrWhiteSpace($ArduinoCli) -or -not (Test-Path $ArduinoCli)) {
    Write-Error "arduino-cli.exe not found. Pass -ArduinoCli <path>."
    exit 1
}

function Resolve-CcacheExecutable {
    param([string]$RootDir)

    $cmd = Get-Command "ccache.exe" -ErrorAction SilentlyContinue
    if ($cmd) {
        return $cmd.Source
    }

    $wingetLink = Join-Path $env:LOCALAPPDATA "Microsoft\WinGet\Links\ccache.exe"
    if (Test-Path $wingetLink) {
        return $wingetLink
    }

    $wingetPkgRoot = Join-Path $env:LOCALAPPDATA "Microsoft\WinGet\Packages"
    if (Test-Path $wingetPkgRoot) {
        $pkgMatch = Get-ChildItem -Path $wingetPkgRoot -Filter "Ccache.Ccache*" -Directory -ErrorAction SilentlyContinue |
            ForEach-Object { Get-ChildItem -Path $_.FullName -Filter "ccache.exe" -Recurse -ErrorAction SilentlyContinue } |
            Select-Object -First 1
        if ($pkgMatch) {
            return $pkgMatch.FullName
        }
    }

    $localTool = Join-Path $RootDir "tools\ccache\ccache.exe"
    if (Test-Path $localTool) {
        return $localTool
    }

    return ""
}

$CcacheExe = Resolve-CcacheExecutable -RootDir $BuildCacheRoot
if (-not [string]::IsNullOrWhiteSpace($CcacheExe)) {
    Write-Host "[*] Compiler cache: $CcacheExe"
} else {
    Write-Host "[*] Compiler cache: not found (run extras/tools/setup_esp32_ccache.ps1 to enable ccache)"
}

function Get-CcacheStats {
    param([string]$ExePath)

    if ([string]::IsNullOrWhiteSpace($ExePath) -or -not (Test-Path $ExePath)) {
        return $null
    }

    $stats = @{ Direct = 0L; Preprocessed = 0L; Miss = 0L }
    $prevPref = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    try {
        $lines = & $ExePath --print-stats 2>$null
        if ($LASTEXITCODE -ne 0) {
            return $null
        }
        foreach ($line in $lines) {
            $parts = $line -split "`t"
            if ($parts.Count -ge 2) {
                $val = 0L
                if ([long]::TryParse($parts[1].Trim(), [ref]$val)) {
                    switch ($parts[0].Trim()) {
                        "direct_cache_hit"       { $stats.Direct = $val }
                        "preprocessed_cache_hit" { $stats.Preprocessed = $val }
                        "cache_miss"             { $stats.Miss = $val }
                    }
                }
            }
        }
    } finally {
        $ErrorActionPreference = $prevPref
    }
    return $stats
}

function Invoke-GitCapture {
    param(
        [string]$RepoPath,
        [string[]]$GitArgs
    )

    $prevPref = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    try {
        $out = & git -C $RepoPath @GitArgs 2>$null
        $code = $LASTEXITCODE
    } finally {
        $ErrorActionPreference = $prevPref
    }
    return @{ ExitCode = $code; Lines = @($out) }
}

function Get-RepoChangedPaths {
    param(
        [string]$RepoPath,
        [string]$CompareBase
    )

    if (-not (Test-Path $RepoPath)) {
        return @{ GitOk = $false; Paths = @() }
    }

    $wt = Invoke-GitCapture -RepoPath $RepoPath -GitArgs @("rev-parse", "--is-inside-work-tree")
    if ($wt.ExitCode -ne 0 -or ($wt.Lines -join "").Trim() -ne "true") {
        return @{ GitOk = $false; Paths = @() }
    }

    $pathSet = New-Object 'System.Collections.Generic.HashSet[string]' ([System.StringComparer]::OrdinalIgnoreCase)

    $st = Invoke-GitCapture -RepoPath $RepoPath -GitArgs @("status", "--porcelain")
    if ($st.ExitCode -ne 0) {
        return @{ GitOk = $false; Paths = @() }
    }
    foreach ($line in $st.Lines) {
        if ([string]::IsNullOrWhiteSpace($line) -or $line.Length -lt 4) { continue }
        $rawPath = $line.Substring(3).Trim()
        if ($rawPath -match '^(.+?) -> (.+)$') {
            $p1 = ($Matches[1].Trim().Trim('"') -replace "\\", "/")
            $p2 = ($Matches[2].Trim().Trim('"') -replace "\\", "/")
            if ($p1) { [void]$pathSet.Add($p1) }
            if ($p2) { [void]$pathSet.Add($p2) }
        } else {
            $p = ($rawPath.Trim('"') -replace "\\", "/")
            if ($p) { [void]$pathSet.Add($p) }
        }
    }

    if (-not [string]::IsNullOrWhiteSpace($CompareBase)) {
        $baseCheck = Invoke-GitCapture -RepoPath $RepoPath -GitArgs @("rev-parse", "--verify", "$CompareBase^{commit}")
        if ($baseCheck.ExitCode -ne 0) {
            return @{ GitOk = $false; Paths = @() }
        }
        $df = Invoke-GitCapture -RepoPath $RepoPath -GitArgs @("diff", "--name-only", "$CompareBase...HEAD")
        if ($df.ExitCode -ne 0) {
            return @{ GitOk = $false; Paths = @() }
        }
        foreach ($line in $df.Lines) {
            $p = ($line.Trim().Trim('"') -replace "\\", "/")
            if ($p) { [void]$pathSet.Add($p) }
        }
    } else {
        $up = Invoke-GitCapture -RepoPath $RepoPath -GitArgs @("rev-parse", "--verify", '@{u}')
        if ($up.ExitCode -eq 0) {
            $df = Invoke-GitCapture -RepoPath $RepoPath -GitArgs @("diff", "--name-only", '@{u}...HEAD')
            if ($df.ExitCode -ne 0) {
                return @{ GitOk = $false; Paths = @() }
            }
            foreach ($line in $df.Lines) {
                $p = ($line.Trim().Trim('"') -replace "\\", "/")
                if ($p) { [void]$pathSet.Add($p) }
            }
        }
    }

    return @{ GitOk = $true; Paths = @($pathSet) }
}

function Test-FirmwarePath {
    param([string]$RelPath)

    $norm = ($RelPath -replace "\\", "/").Trim()
    if ([string]::IsNullOrWhiteSpace($norm)) { return $false }
    if ($norm -match '\.(ino|c|cpp|h|hpp|s)$') { return $true }
    $leaf = Split-Path -Leaf $norm
    if ($leaf -imatch '^(lv_conf\.h|partitions\.csv|library\.properties|build_opt\.h|sdkconfig)$') {
        return $true
    }
    return $false
}

$Fqbn = "esp32:esp32:esp32s3:UploadSpeed=921600,USBMode=hwcdc,CDCOnBoot=cdc,PSRAM=opi,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB"
$ResolvedExportDir = ""
if (-not [string]::IsNullOrWhiteSpace($ExportDir)) {
    $ResolvedExportDir = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($ExportDir)
    New-Item -ItemType Directory -Force -Path $ResolvedExportDir | Out-Null
}

$SketchesCacheRoot = Join-Path $BuildCacheRoot "sketches"
New-Item -ItemType Directory -Force -Path $SketchesCacheRoot | Out-Null

function Write-OtaManifest {
    param(
        [string]$Label,
        [string]$OutDir
    )
    $binFile = Get-ChildItem -Path $OutDir -Filter "*.ino.bin" -ErrorAction SilentlyContinue | Select-Object -First 1
    if (-not $binFile) {
        Write-Warning "No .ino.bin found in $OutDir for $Label"
        return
    }
    $rawBytes = [System.IO.File]::ReadAllBytes($binFile.FullName)
    $latin1 = [System.Text.Encoding]::GetEncoding("ISO-8859-1").GetString($rawBytes)
    $app = ""; $board = ""; $fw = ""
    if ($latin1 -match "FIC_APP_TAG:APP=([A-Za-z0-9._+-]+);BOARD=([A-Za-z0-9._+-]+);FW=([A-Za-z0-9._+-]+)`n") {
        $app = $Matches[1]
        $board = $Matches[2]
        $fw = $Matches[3]
    }
    $sha256 = (Get-FileHash -Path $binFile.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
    $manifest = [ordered]@{
        app        = $app
        board      = $board
        fw         = $fw
        sha256     = $sha256
        size_bytes = $binFile.Length
        bin_file   = $binFile.Name
    }
    $manifestPath = Join-Path $OutDir "$Label.ota.json"
    $manifest | ConvertTo-Json -Depth 3 | Set-Content -Path $manifestPath -Encoding ASCII
    $tagSummary = if ($app) { "APP=$app BOARD=$board FW=$fw" } else { "NO_FIC_APP_TAG" }
    Write-Host "[EXPORT] $Label -> $($binFile.Name) ($($binFile.Length) B) [$tagSummary] sha256=$($sha256.Substring(0, 12))..."
}

$script:CompiledCount = 0
$script:SkippedCount = 0

function Invoke-SketchCompile {
    param(
        [string]$Label,
        [string]$SketchPath,
        [bool]$ShouldCompile,
        [string]$Reason
    )
    if (-not (Test-Path $SketchPath)) {
        Write-Warning "Skipping $Label (not found at $SketchPath)"
        $script:SkippedCount++
        return
    }
    if (-not $ShouldCompile) {
        Write-Host "[SKIP] $Label (no firmware-affecting files changed; pass -Force to override)"
        $script:SkippedCount++
        return
    }

    Write-Host "=== Compiling $Label ($SketchPath) [$Reason] ==="
    $sketchBuildPath = Join-Path $SketchesCacheRoot $Label
    New-Item -ItemType Directory -Force -Path $sketchBuildPath | Out-Null

    $cliArgs = @("compile", "--fqbn", $Fqbn, $SketchPath, "--warnings", "default", "--build-path", $sketchBuildPath)
    if ($Clean) {
        $cliArgs += "--clean"
    }
    if ($Jobs -gt 0) {
        $cliArgs += @("--jobs", "$Jobs")
    }
    $targetOutDir = ""
    if (-not [string]::IsNullOrWhiteSpace($ResolvedExportDir)) {
        $targetOutDir = Join-Path $ResolvedExportDir $Label
        New-Item -ItemType Directory -Force -Path $targetOutDir | Out-Null
        $cliArgs += @("--output-dir", $targetOutDir)
    }

    $statsBefore = Get-CcacheStats -ExePath $CcacheExe
    $sw = [System.Diagnostics.Stopwatch]::StartNew()
    $prevPref = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    try {
        $out = & $ArduinoCli @cliArgs 2>&1
        $exitCode = $LASTEXITCODE
    } finally {
        $ErrorActionPreference = $prevPref
    }
    $sw.Stop()
    $statsAfter = Get-CcacheStats -ExePath $CcacheExe

    $out | ForEach-Object { Write-Host $_ }
    if ($exitCode -ne 0) {
        throw "Compilation failed for $Label (exit $exitCode)"
    }
    $text = $out -join "`n"
    if ($text -match "warning:") {
        throw "Compiler warning detected during $Label build"
    }

    $dramSummary = "DRAM0: n/a"
    if ($text -match "Global variables use (\d+) bytes \((\d+)%\)") {
        $dramBytes = [int]$Matches[1]
        $dramPct = [int]$Matches[2]
        $dramSummary = "DRAM0: $dramBytes B ($dramPct%)"
        if ($dramPct -gt 25) {
            throw "Static DRAM0 exceeded 25% ($dramPct%) for $Label"
        }
    }

    $ccacheSummary = "ccache: n/a"
    if ($statsBefore -and $statsAfter) {
        $d = [Math]::Max(0L, $statsAfter.Direct - $statsBefore.Direct)
        $p = [Math]::Max(0L, $statsAfter.Preprocessed - $statsBefore.Preprocessed)
        $m = [Math]::Max(0L, $statsAfter.Miss - $statsBefore.Miss)
        $hits = $d + $p
        $tot = $hits + $m
        $rate = if ($tot -gt 0) { [Math]::Round((100.0 * $hits) / $tot, 1) } else { 0.0 }
        $ccacheSummary = "ccache: $hits/$tot hits ($rate%, direct=$d, preproc=$p, miss=$m)"
    }

    $elapsedSec = [Math]::Round($sw.Elapsed.TotalSeconds, 2)
    Write-Host "[TIME] ${Label}: ${elapsedSec}s | $dramSummary | $ccacheSummary"

    if (-not [string]::IsNullOrWhiteSpace($targetOutDir)) {
        Write-OtaManifest -Label $Label -OutDir $targetOutDir
    }
    $script:CompiledCount++
}

function Invoke-PyCompileGate {
    param([string]$RootDir)

    $sw = [System.Diagnostics.Stopwatch]::StartNew()
    $pyFiles = @()
    foreach ($sub in @("scripts", "extras")) {
        $subPath = Join-Path $RootDir $sub
        if (Test-Path $subPath) {
            $pyFiles += Get-ChildItem -Path $subPath -Filter "*.py" -Recurse -File |
                Where-Object { $_.FullName -notmatch '\\__pycache__\\' } |
                Select-Object -ExpandProperty FullName
        }
    }
    if ($pyFiles.Count -gt 0) {
        $prevPref = $ErrorActionPreference
        $ErrorActionPreference = "Continue"
        try {
            & python -m py_compile @pyFiles
            $code = $LASTEXITCODE
        } finally {
            $ErrorActionPreference = $prevPref
        }
        if ($code -ne 0) {
            throw "py_compile failed (exit $code)"
        }
    }
    $sw.Stop()
    $sec = [Math]::Round($sw.Elapsed.TotalSeconds, 2)
    Write-Host "[PASS] py_compile verified $($pyFiles.Count) Python files in ${sec}s."
}

Push-Location $CoreRoot
try {
    $prevPref = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    try {
        python scripts/check_secrets.py
        if ($LASTEXITCODE -ne 0) { throw "check_secrets.py failed" }

        python extras/unit_tests/run_tests.py
        if ($LASTEXITCODE -ne 0) { throw "run_tests.py failed" }
    } finally {
        $ErrorActionPreference = $prevPref
    }

    Invoke-PyCompileGate -RootDir $CoreRoot

    $forceAll = $Force.IsPresent -or $Clean.IsPresent -or (-not [string]::IsNullOrWhiteSpace($ResolvedExportDir))
    $forceReason = if ($Force) { "-Force" } elseif ($Clean) { "-Clean" } elseif (-not [string]::IsNullOrWhiteSpace($ResolvedExportDir)) { "-ExportDir" } else { "" }

    $coreGit = Get-RepoChangedPaths -RepoPath $CoreRoot -CompareBase $BaseRef
    $coreLibDirty = (-not $coreGit.GitOk)
    $coreExampleDirty = $false
    if ($coreGit.GitOk) {
        foreach ($p in $coreGit.Paths) {
            if (Test-FirmwarePath -RelPath $p) {
                if ($p -imatch '^src/' -or $p -ieq 'library.properties') {
                    $coreLibDirty = $true
                } elseif ($p -imatch '^examples/CoreSmoke_35B/') {
                    $coreExampleDirty = $true
                }
            }
        }
    }

    if ($Target -eq "All" -or $Target -eq "Core") {
        $runCore = $forceAll -or $coreLibDirty -or $coreExampleDirty
        $reasonCore = if ($forceAll) { $forceReason } elseif (-not $coreGit.GitOk) { "git-unavailable" } elseif ($coreLibDirty) { "core-src-changed" } else { "example-changed" }
        Invoke-SketchCompile -Label "CoreSmoke_35B" -SketchPath (Join-Path $CoreRoot "examples\CoreSmoke_35B") -ShouldCompile $runCore -Reason $reasonCore
    }

    $instrumentSpecs = @(
        @{ Key = "Rover"; Label = "RTK_Rover"; Dir = $RoverDir },
        @{ Key = "Mfs";   Label = "Magnetic_Field_Scanner"; Dir = $MfsDir },
        @{ Key = "Dpm";   Label = "Differential_Pressure_Meter"; Dir = $DpmDir }
    )

    foreach ($spec in $instrumentSpecs) {
        if ($Target -ne "All" -and $Target -ne $spec.Key) { continue }
        $shouldRun = $forceAll -or $coreLibDirty
        $reason = if ($forceAll) { $forceReason } elseif ($coreLibDirty) { "core-src-changed" } else { "" }

        if (-not $shouldRun) {
            $repoGit = Get-RepoChangedPaths -RepoPath $spec.Dir -CompareBase $BaseRef
            if (-not $repoGit.GitOk) {
                $shouldRun = $true
                $reason = "git-unavailable"
            } else {
                foreach ($p in $repoGit.Paths) {
                    if ($p -inotmatch '^(docs|scripts|extras|build)/' -and (Test-FirmwarePath -RelPath $p)) {
                        $shouldRun = $true
                        $reason = "repo-firmware-changed"
                        break
                    }
                }
            }
        }

        Invoke-SketchCompile -Label $spec.Label -SketchPath $spec.Dir -ShouldCompile $shouldRun -Reason $reason
    }
} finally {
    Pop-Location
}

$TotalStopwatch.Stop()
$totalSec = [Math]::Round($TotalStopwatch.Elapsed.TotalSeconds, 2)
Write-Host "[PASS] CI verification complete ($Target): compiled=$($script:CompiledCount), skipped=$($script:SkippedCount), total=${totalSec}s."
