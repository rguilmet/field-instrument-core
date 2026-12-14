param(
    [ValidateSet("All", "Core", "Rover", "Mfs", "Dpm")]
    [string]$Target = "All",
    [string]$ArduinoCli = "",
    [string]$ExportDir = "",
    [int]$Jobs = 2
)

$ErrorActionPreference = "Stop"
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

$Fqbn = "esp32:esp32:esp32s3:UploadSpeed=921600,USBMode=hwcdc,CDCOnBoot=cdc,PSRAM=opi,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB"
$ResolvedExportDir = ""
if (-not [string]::IsNullOrWhiteSpace($ExportDir)) {
    $ResolvedExportDir = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($ExportDir)
    New-Item -ItemType Directory -Force -Path $ResolvedExportDir | Out-Null
}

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

function Invoke-SketchCompile {
    param(
        [string]$Label,
        [string]$SketchPath
    )
    if (-not (Test-Path $SketchPath)) {
        Write-Warning "Skipping $Label (not found at $SketchPath)"
        return
    }
    Write-Host "=== Compiling $Label ($SketchPath) ==="
    $cliArgs = @("compile", "--fqbn", $Fqbn, $SketchPath, "--warnings", "default")
    if ($Jobs -gt 0) {
        $cliArgs += @("--jobs", "$Jobs")
    }
    $targetOutDir = ""
    if (-not [string]::IsNullOrWhiteSpace($ResolvedExportDir)) {
        $targetOutDir = Join-Path $ResolvedExportDir $Label
        New-Item -ItemType Directory -Force -Path $targetOutDir | Out-Null
        $cliArgs += @("--output-dir", $targetOutDir)
    }
    $out = & $ArduinoCli @cliArgs 2>&1
    $exitCode = $LASTEXITCODE
    $out | ForEach-Object { Write-Host $_ }
    if ($exitCode -ne 0) {
        throw "Compilation failed for $Label (exit $exitCode)"
    }
    $text = $out -join "`n"
    if ($text -match "warning:") {
        throw "Compiler warning detected during $Label build"
    }
    if ($text -match "Global variables use (\d+) bytes \((\d+)%\)") {
        $dramPct = [int]$Matches[2]
        if ($dramPct -gt 25) {
            throw "Static DRAM0 exceeded 25% ($dramPct%) for $Label"
        }
    }
    if (-not [string]::IsNullOrWhiteSpace($targetOutDir)) {
        Write-OtaManifest -Label $Label -OutDir $targetOutDir
    }
}

Push-Location $CoreRoot
try {
    python scripts/check_secrets.py
    if ($LASTEXITCODE -ne 0) { throw "check_secrets.py failed" }

    python extras/unit_tests/run_tests.py
    if ($LASTEXITCODE -ne 0) { throw "run_tests.py failed" }

    if ($Target -eq "All" -or $Target -eq "Core") {
        Invoke-SketchCompile -Label "CoreSmoke_35B" -SketchPath (Join-Path $CoreRoot "examples\CoreSmoke_35B")
    }
    if ($Target -eq "All" -or $Target -eq "Rover") {
        Invoke-SketchCompile -Label "RTK_Rover" -SketchPath $RoverDir
    }
    if ($Target -eq "All" -or $Target -eq "Mfs") {
        Invoke-SketchCompile -Label "Magnetic_Field_Scanner" -SketchPath $MfsDir
    }
    if ($Target -eq "All" -or $Target -eq "Dpm") {
        Invoke-SketchCompile -Label "Differential_Pressure_Meter" -SketchPath $DpmDir
    }
} finally {
    Pop-Location
}

Write-Host "[PASS] CI verification complete ($Target)."
