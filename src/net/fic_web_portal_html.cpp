#include "fic_web_portal_html.h"

#include <pgmspace.h>

namespace {

static const char kPortalSpaHtml[] PROGMEM = R"FIC_SPA(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Field Instrument Portal</title>
<style>
*{box-sizing:border-box}
body{font-family:-apple-system,BlinkMacSystemFont,Segoe UI,Roboto,sans-serif;margin:0;padding:16px;background:#0f172a;color:#e2e8f0;font-size:14px}
a{color:#38bdf8;text-decoration:none}a:hover{text-decoration:underline}
.hdr{display:flex;flex-wrap:wrap;justify-content:space-between;align-items:center;gap:10px;border-bottom:1px solid #243447;padding-bottom:12px;margin-bottom:14px}
.hdr h1{margin:0;font-size:20px;color:#00ffaa}
.meta{font-size:12px;color:#94a3b8;font-family:monospace;margin-top:4px}
.tok-box{display:flex;align-items:center;gap:6px;font-size:12px}
.tok-box input{background:#1e293b;border:1px solid #334155;color:#e2e8f0;padding:5px 8px;border-radius:4px;width:150px;font-family:monospace}
.tabs{display:flex;flex-wrap:wrap;gap:6px;margin-bottom:14px}
.tab{background:#1e293b;color:#94a3b8;border:1px solid #334155;padding:8px 14px;border-radius:6px;cursor:pointer;font-weight:600}
.tab.active{background:#0284c7;color:#fff;border-color:#38bdf8}
.pane{display:none}.pane.active{display:block}
.card{background:#1e293b;border:1px solid #29384d;border-radius:8px;padding:12px;margin-bottom:12px}
.banner{padding:9px 12px;border-radius:6px;margin-bottom:12px;font-weight:600;font-size:13px}
.b-warn{background:#451a03;border:1px solid #f59e0b;color:#fde68a}
.b-err{background:#450a0a;border:1px solid #ef4444;color:#fecaca}
.b-ok{background:#052e16;border:1px solid #22c55e;color:#bbf7d0}
.b-info{background:#0c4a6e;border:1px solid #38bdf8;color:#bae6fd}
.row{display:flex;flex-wrap:wrap;align-items:center;gap:8px;margin-bottom:8px}
button,.btn{background:#243447;color:#e2e8f0;border:1px solid #3b4f68;padding:6px 11px;border-radius:5px;cursor:pointer;font-size:12px;font-weight:600}
button:hover:not(:disabled){background:#334e68;color:#00ffaa}
button:disabled{opacity:.45;cursor:not-allowed}
.btn-pri{background:#00ffaa;color:#0f172a;border-color:#00ffaa}.btn-pri:hover:not(:disabled){background:#34d399;color:#0f172a}
.btn-del{background:#7f1d1d;color:#fecaca;border-color:#ef4444}.btn-del:hover:not(:disabled){background:#b91c1c;color:#fff}
.btn-fs.active{background:#0284c7;color:#fff;border-color:#38bdf8}
input[type=text],input[type=search]{background:#0f172a;border:1px solid #334155;color:#e2e8f0;padding:6px 9px;border-radius:5px;font-size:13px}
.bar-bg{height:10px;background:#0f172a;border-radius:5px;overflow:hidden;border:1px solid #334155;margin-top:6px}
.bar-fg{height:100%;background:linear-gradient(90deg,#00ffaa,#38bdf8);width:0;transition:width .25s}
.tbl-wrap{overflow-x:auto;border:1px solid #243447;border-radius:8px;background:#16202c}
table{width:100%;border-collapse:collapse;font-family:monospace;font-size:12.5px}
th,td{padding:8px 10px;text-align:left;border-bottom:1px solid #233142;white-space:nowrap}
th{background:#1e293b;color:#38bdf8;cursor:pointer;user-select:none}
tr:hover{background:#1e2d3d}
.bdg{display:inline-block;padding:1px 6px;border-radius:4px;font-size:10px;font-weight:700;margin-left:5px}
.bdg-lock{background:#78350f;color:#fde68a;border:1px solid #f59e0b}
.bdg-cfg{background:#1e3a8a;color:#bfdbfe;border:1px solid #3b82f6}
.grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(175px,1fr));gap:8px;margin-bottom:12px}
.kpi{background:#16202c;border:1px solid #243447;border-radius:6px;padding:10px}
.kpi .k{font-size:11px;color:#94a3b8;text-transform:uppercase}.kpi .v{font-size:16px;font-weight:700;color:#00ffaa;font-family:monospace;margin-top:3px}
.kpi .s{font-size:11px;color:#cbd5e1;font-family:monospace;margin-top:2px}
pre{background:#0b1220;border:1px solid #243447;border-radius:6px;padding:10px;overflow:auto;max-height:420px;font-size:12px;line-height:1.4;color:#cbd5e1;margin:0;white-space:pre-wrap;word-break:break-word}
.act a{margin-right:8px}.del-link{color:#f87171}
.hidden{display:none!important}
</style>
</head>
<body>
<div class="hdr">
  <div>
    <h1 id="p_title">Field Instrument Portal</h1>
    <div class="meta" id="p_meta">Loading device info...</div>
  </div>
  <div class="tok-box" id="tok_wrap">
    <label for="tok_in">X-FIC-Token:</label>
    <input id="tok_in" type="password" placeholder="optional token" autocomplete="off">
  </div>
</div>

<div id="lock_banner" class="banner b-warn hidden"></div>
<div id="toast" class="banner b-info hidden"></div>

<div class="tabs">
  <button class="tab active" data-tab="files" onclick="showTab('files')">Files</button>
  <button class="tab" data-tab="diag" onclick="showTab('diag')">Diagnostics &amp; Logs</button>
  <button class="tab" data-tab="ota" onclick="showTab('ota')">Firmware OTA</button>
  <button class="tab" data-tab="cmd" onclick="showTab('cmd')">Remote Console</button>
</div>

<div id="tab_files" class="pane active">
  <div class="card">
    <div class="row">
      <div id="fs_btns" class="row" style="margin:0"></div>
      <span id="cap_txt" style="font-family:monospace;font-size:12px;color:#94a3b8;margin-left:auto"></span>
    </div>
    <div class="bar-bg"><div id="cap_bar" class="bar-fg"></div></div>
  </div>

  <div class="card">
    <div class="row" style="margin:0">
      <strong style="color:#38bdf8">Upload File</strong>
      <input type="file" id="up_file" style="color:#e2e8f0">
      <button id="up_btn" class="btn-pri" onclick="doUpload()">Upload</button>
      <span id="up_msg" style="font-size:12px;color:#94a3b8"></span>
    </div>
  </div>

  <div class="card">
    <div class="row">
      <button onclick="setSort('mtime','desc')">Newest</button>
      <button onclick="setSort('mtime','asc')">Oldest</button>
      <button onclick="setSort('name','asc')">Name A-Z</button>
      <button onclick="setSort('name','desc')">Name Z-A</button>
      <button onclick="setSort('size','desc')">Largest</button>
      <input id="file_q" type="search" placeholder="Filter files..." oninput="renderFiles()" style="margin-left:auto;width:180px">
      <button onclick="loadFiles()">Refresh</button>
    </div>
    <div class="row" style="margin-bottom:0">
      <button onclick="selPreset('all')">Select All</button>
      <button onclick="selPreset('logs')">Select Logs</button>
      <button onclick="selPreset('bmp')">Select Images</button>
      <button onclick="selPreset('none')">Clear</button>
      <button id="del_sel_btn" class="btn-del" onclick="deleteSelected()" disabled>Delete Selected (0)</button>
      <span id="file_cnt" style="font-size:12px;color:#94a3b8;margin-left:auto"></span>
    </div>
  </div>

  <div class="tbl-wrap">
    <table>
      <thead>
        <tr>
          <th style="width:32px"><input type="checkbox" id="chk_hdr" onclick="toggleAllHdr(this.checked)"></th>
          <th onclick="toggleSort('path')">File Path</th>
          <th onclick="toggleSort('mtime')">Date / Time</th>
          <th onclick="toggleSort('size')">Size</th>
          <th>Actions</th>
        </tr>
      </thead>
      <tbody id="file_tbody"><tr><td colspan="5">Loading...</td></tr></tbody>
    </table>
  </div>
</div>

<div id="tab_diag" class="pane">
  <div class="row">
    <button class="btn-pri" onclick="loadDiag()">Refresh Now</button>
    <label style="font-size:12px;cursor:pointer"><input type="checkbox" id="auto_diag" onchange="toggleAutoDiag()"> Auto-Refresh (3s)</label>
    <span id="diag_ts" style="font-size:12px;color:#94a3b8;font-family:monospace;margin-left:auto"></span>
  </div>
  <div id="health_err" class="banner b-err hidden"></div>
  <div class="grid" id="kpi_grid"></div>
  <div class="card">
    <div class="row">
      <strong style="color:#38bdf8">Live FICLOG L1 (last 120)</strong>
      <button onclick="setLogCat('')">ALL</button>
      <button onclick="setLogCat('|EVT|')">EVT</button>
      <button onclick="setLogCat('|FLT|')">FLT</button>
      <button onclick="setLogCat('|AGG|')">AGG</button>
      <button onclick="setLogCat('|CMD|')">CMD</button>
      <input id="log_q" type="search" placeholder="Search logs..." oninput="renderLogs()" style="margin-left:auto;width:180px">
    </div>
    <pre id="log_pre">Loading logs...</pre>
  </div>
</div>

<div id="tab_ota" class="pane">
  <div class="card">
    <h3 style="margin:0 0 8px 0;color:#38bdf8">Browser Wi-Fi OTA Update</h3>
    <div id="ota_info" class="meta" style="margin-bottom:10px"></div>
    <div id="ota_gate" class="banner b-warn hidden"></div>
    <div class="row">
      <input type="file" id="ota_file" accept=".bin" onchange="inspectOtaBin(this.files[0])" style="color:#e2e8f0">
      <button id="ota_go" class="btn-pri" onclick="startOta()" disabled>Flash Firmware</button>
    </div>
    <div id="ota_scan" class="banner b-info hidden"></div>
    <div class="bar-bg"><div id="ota_bar" class="bar-fg"></div></div>
    <div id="ota_status" class="meta" style="margin-top:8px"></div>
  </div>
</div>

<div id="tab_cmd" class="pane">
  <div id="cmd_banner" class="banner b-info">Checking remote console state...</div>
  <div class="card">
    <div class="row">
      <button onclick="runCmd('VER')">VER</button>
      <button onclick="runCmd('HEALTH')">HEALTH</button>
      <button onclick="runCmd('LIFE')">LIFE</button>
      <button onclick="runCmd('STACK')">STACK</button>
      <button onclick="runCmd('I2C SCAN')">I2C SCAN</button>
      <button onclick="runCmd('LOGDUMP 40')">LOGDUMP 40</button>
      <button onclick="runCmd('HELP')">HELP</button>
    </div>
    <div class="row" style="margin-bottom:0">
      <input id="cmd_in" type="text" placeholder="Enter command (e.g. STATUS, VER, HELP)" style="flex:1" onkeydown="if(event.key==='Enter')sendCmdInput()">
      <button class="btn-pri" onclick="sendCmdInput()">Send</button>
      <button onclick="$('cmd_out').textContent=''">Clear</button>
    </div>
  </div>
  <pre id="cmd_out">Ready.</pre>
</div>

<script>
var S = {
  info: null,
  curFs: 'sd',
  files: [],
  sel: {},
  sortKey: 'mtime',
  sortDir: 'desc',
  rawLogs: '',
  logCat: '',
  diagTimer: null,
  otaFile: null,
  otaCompat: false
};
function $(id){ return document.getElementById(id); }
function esc(s){ return String(s||'').replace(/&/g,'&amp;').replace(/</g,'&lt;').replace(/>/g,'&gt;').replace(/"/g,'&quot;'); }
function fmtBytes(b){
  b = Number(b)||0;
  if(b < 1024) return b + ' B';
  if(b < 1048576) return (b/1024).toFixed(1) + ' KB';
  if(b < 1073741824) return (b/1048576).toFixed(2) + ' MB';
  return (b/1073741824).toFixed(2) + ' GB';
}
function getTok(){ return ($('tok_in').value || '').trim(); }
function authHdrs(){ var t = getTok(); return t ? {'X-FIC-Token': t} : {}; }
function toast(msg, cls){
  var el = $('toast');
  el.className = 'banner ' + (cls || 'b-info');
  el.textContent = msg;
  el.classList.remove('hidden');
  setTimeout(function(){ el.classList.add('hidden'); }, 6000);
}
$('tok_in').value = sessionStorage.getItem('fic_token') || '';
$('tok_in').addEventListener('input', function(){ sessionStorage.setItem('fic_token', getTok()); });

function showTab(name){
  var tabs = document.querySelectorAll('.tab');
  for(var i=0;i<tabs.length;i++) tabs[i].classList.toggle('active', tabs[i].getAttribute('data-tab')===name);
  var panes = document.querySelectorAll('.pane');
  for(var j=0;j<panes.length;j++) panes[j].classList.toggle('active', panes[j].id==='tab_'+name);
  if(name==='diag') loadDiag();
  if(name==='files') loadFiles();
}

function loadInfo(){
  return fetch('/api/info').then(function(r){ return r.json(); }).then(function(d){
    S.info = d;
    document.title = (d.title || 'Field Instrument Portal') + (d.fw ? (' ' + d.fw) : '');
    $('p_title').textContent = document.title;
    var mdns = d.mdns ? (' | http://' + d.mdns + '.local/') : '';
    $('p_meta').textContent = 'APP=' + (d.app||'?') + ' | BOARD=' + (d.board||'unset') + ' | FIC ' + (d.fic||'') + ' | IP ' + (d.ip||'') + (d.softap ? ' (SoftAP)' : '') + mdns;
    if(d.write_locked){
      $('lock_banner').textContent = 'STORAGE LOCKED: ' + (d.lock_reason || 'Active field operation') + ' (uploads, deletes, and OTA disabled)';
      $('lock_banner').classList.remove('hidden');
      $('up_btn').disabled = true;
    } else {
      $('lock_banner').classList.add('hidden');
      $('up_btn').disabled = false;
    }
    var fhtml = '';
    if(d.has_sd) fhtml += '<button class="btn-fs" id="fs_sd" onclick="switchFs(\'sd\')">' + esc(d.sd_label||'SD Card') + '</button>';
    if(d.has_ffat) fhtml += '<button class="btn-fs" id="fs_ffat" onclick="switchFs(\'ffat\')">' + esc(d.ffat_label||'Internal Flash') + '</button>';
    $('fs_btns').innerHTML = fhtml;
    if(!d.has_sd && d.has_ffat) S.curFs = 'ffat';
    else if(d.has_sd && S.curFs !== 'ffat') S.curFs = 'sd';
    updateFsButtons();

    $('ota_info').textContent = 'Target: APP=' + (d.app||'unset') + ' | BOARD=' + (d.board||'unset') + ' | Current FW=' + (d.fw||'?') + ' | Token required: ' + (d.token_required ? 'YES' : 'NO');
    if(!d.ota_ready){
      $('ota_gate').textContent = 'OTA is not enabled on this firmware (app_id/board_id/ota_enabled not configured).';
      $('ota_gate').classList.remove('hidden');
    } else if(d.write_locked){
      $('ota_gate').textContent = 'OTA blocked while storage is write-locked: ' + (d.lock_reason || 'active operation');
      $('ota_gate').classList.remove('hidden');
    } else {
      $('ota_gate').classList.add('hidden');
    }

    var cb = $('cmd_banner');
    if(d.remote_cmd_armed){
      cb.className = 'banner b-ok';
      cb.textContent = 'REMOTE CONSOLE ARMED (POST /api/cmd active' + (d.token_required ? ', X-FIC-Token required' : '') + ')';
    } else {
      cb.className = 'banner b-warn';
      cb.textContent = 'REMOTE CONSOLE DISARMED (HTTP 403): Set "remote_cmd_enabled": true in settings.json to enable remote commands.';
    }
  }).catch(function(e){
    $('p_meta').textContent = 'Failed to load /api/info: ' + e.message;
  });
}

function updateFsButtons(){
  var sd = $('fs_sd'), ff = $('fs_ffat');
  if(sd) sd.classList.toggle('active', S.curFs==='sd');
  if(ff) ff.classList.toggle('active', S.curFs==='ffat');
}

function switchFs(fs){ S.curFs = fs; S.sel = {}; updateFsButtons(); loadFiles(); }

function loadFiles(){
  fetch('/api/files?fs=' + encodeURIComponent(S.curFs)).then(function(r){ return r.json(); }).then(function(d){
    if(d.error){ toast(d.error, 'b-err'); return; }
    S.files = d.files || [];
    S.sel = {};
    var tot = Number(d.total_bytes)||0, fre = Number(d.free_bytes)||0;
    var used = tot > fre ? (tot - fre) : 0;
    var pct = tot > 0 ? Math.min(100, (used * 100 / tot)) : 0;
    $('cap_txt').textContent = (d.mounted ? (fmtBytes(fre) + ' free / ' + fmtBytes(tot) + ' total (' + pct.toFixed(1) + '% used)') : 'Not mounted');
    $('cap_bar').style.width = pct.toFixed(1) + '%';
    renderFiles();
  }).catch(function(e){ toast('Failed to load files: ' + e.message, 'b-err'); });
}

function setSort(k, d){ S.sortKey = k; S.sortDir = d; renderFiles(); }
function toggleSort(k){
  if(S.sortKey === k) S.sortDir = (S.sortDir === 'asc') ? 'desc' : 'asc';
  else { S.sortKey = k; S.sortDir = (k === 'path' || k === 'name') ? 'asc' : 'desc'; }
  renderFiles();
}

function getFilteredFiles(){
  var q = ($('file_q').value || '').trim().toLowerCase();
  var list = S.files.filter(function(f){ return !q || f.path.toLowerCase().indexOf(q) >= 0; });
  list.sort(function(a, b){
    var d = (S.sortDir === 'asc') ? 1 : -1;
    if(S.sortKey === 'size') return (a.size - b.size) * d;
    if(S.sortKey === 'mtime') return ((a.mtime - b.mtime) || a.path.localeCompare(b.path)) * d;
    return a.path.localeCompare(b.path) * d;
  });
  return list;
}

function renderFiles(){
  var list = getFilteredFiles();
  $('file_cnt').textContent = list.length + ' / ' + S.files.length + ' files';
  var tb = $('file_tbody');
  if(!list.length){
    tb.innerHTML = '<tr><td colspan="5" style="color:#94a3b8;font-style:italic">No matching files.</td></tr>';
    updateSelCount();
    return;
  }
  var out = '';
  for(var i=0;i<list.length;i++){
    var f = list[i];
    var checked = (!f.protected && S.sel[f.path]) ? ' checked' : '';
    var dis = f.protected ? ' disabled title="Active session log is protected"' : '';
    var badges = '';
    if(f.protected) badges += '<span class="bdg bdg-lock">LOCK</span>';
    if(f.critical) badges += '<span class="bdg bdg-cfg">CFG</span>';
    var dlUrl = '/download?fs=' + encodeURIComponent(S.curFs) + '&file=' + encodeURIComponent(f.path);
    var viewUrl = f.is_bmp ? ('/view?fs=' + encodeURIComponent(S.curFs) + '&file=' + encodeURIComponent(f.path)) : (dlUrl + '&raw=1');
    out += '<tr>';
    out += '<td><input type="checkbox" data-p="' + esc(f.path) + '"' + checked + dis + ' onchange="onChk(this)"></td>';
    out += '<td>' + esc(f.path) + badges + '</td>';
    out += '<td>' + esc(f.dt) + '</td>';
    out += '<td title="' + f.size + ' bytes">' + fmtBytes(f.size) + '</td>';
    out += '<td class="act">';
    out += '<a href="' + viewUrl + '" target="_blank">[View]</a>';
    if(!f.is_bmp) out += '<a href="#" onclick="dlFile(\'' + esc(dlUrl) + '\',\'' + esc(f.name) + '\');return false">[Download]</a>';
    if(!f.protected) out += '<a href="#" class="del-link" onclick="deleteOne(\'' + esc(f.path) + '\');return false">[Delete]</a>';
    out += '</td></tr>';
  }
  tb.innerHTML = out;
  updateSelCount();
}

function onChk(el){ var p = el.getAttribute('data-p'); if(el.checked) S.sel[p] = true; else delete S.sel[p]; updateSelCount(); }
function toggleAllHdr(on){
  var list = getFilteredFiles();
  for(var i=0;i<list.length;i++){
    var f = list[i];
    if(f.protected || f.critical) continue;
    if(on) S.sel[f.path] = true; else delete S.sel[f.path];
  }
  renderFiles();
}
function selPreset(mode){
  S.sel = {};
  if(mode !== 'none'){
    var list = getFilteredFiles();
    for(var i=0;i<list.length;i++){
      var f = list[i];
      if(f.protected || f.critical) continue;
      var ln = f.name.toLowerCase();
      if(mode === 'all') S.sel[f.path] = true;
      else if(mode === 'logs' && (ln.endsWith('.txt') || ln.endsWith('.log'))) S.sel[f.path] = true;
      else if(mode === 'bmp' && f.is_bmp) S.sel[f.path] = true;
    }
  }
  renderFiles();
}
function selectedList(){ return Object.keys(S.sel); }
function updateSelCount(){
  var n = selectedList().length;
  var btn = $('del_sel_btn');
  btn.textContent = 'Delete Selected (' + n + ')';
  btn.disabled = (n === 0) || (S.info && S.info.write_locked);
}

function doDeleteBatch(arr){
  fetch('/api/files/delete?fs=' + encodeURIComponent(S.curFs), {
    method: 'POST',
    headers: {'Content-Type': 'application/json'},
    body: JSON.stringify({fs: S.curFs, files: arr})
  }).then(function(r){ return r.json().then(function(d){ return {ok:r.ok, st:r.status, d:d}; }); })
  .then(function(res){
    if(!res.ok){ toast('Delete failed (' + res.st + '): ' + (res.d.error || res.d.reason || ''), 'b-err'); return; }
    var d = res.d;
    toast('Deleted: ' + d.deleted_count + ' | Skipped: ' + d.skipped_count + ' | Errors: ' + d.error_count, d.error_count ? 'b-warn' : 'b-ok');
    loadFiles();
  }).catch(function(e){ toast('Delete error: ' + e.message, 'b-err'); });
}

function deleteSelected(){
  var arr = selectedList();
  if(!arr.length) return;
  if(!confirm('Delete ' + arr.length + ' selected file(s) from ' + S.curFs.toUpperCase() + '?')) return;
  doDeleteBatch(arr);
}

function deleteOne(p){
  if(!confirm('Delete ' + p + '?')) return;
  doDeleteBatch([p]);
}

function doUpload(){
  var f = $('up_file').files[0];
  if(!f){ toast('Choose a file first.', 'b-warn'); return; }
  var fd = new FormData();
  fd.append('f', f, f.name);
  $('up_btn').disabled = true;
  $('up_msg').textContent = 'Uploading...';
  fetch('/upload?fs=' + encodeURIComponent(S.curFs), {method: 'POST', body: fd})
  .then(function(r){
    $('up_btn').disabled = false;
    if(r.status === 423) return r.text().then(function(t){ $('up_msg').textContent = t; toast(t, 'b-err'); });
    $('up_msg').textContent = 'Uploaded ' + f.name;
    $('up_file').value = '';
    loadFiles();
  }).catch(function(e){ $('up_btn').disabled = false; $('up_msg').textContent = 'Error: ' + e.message; });
}

function dlFile(url, name){
  fetch(url).then(function(r){ if(!r.ok) throw new Error('HTTP ' + r.status); return r.blob(); })
  .then(function(blob){
    var mime = name.endsWith('.csv') ? 'text/csv;charset=utf-8' : (name.endsWith('.json') ? 'application/json;charset=utf-8' : 'text/plain;charset=utf-8');
    var a = document.createElement('a');
    a.href = URL.createObjectURL(new Blob([blob], {type: mime}));
    a.download = name;
    document.body.appendChild(a); a.click();
    setTimeout(function(){ URL.revokeObjectURL(a.href); a.remove(); }, 2000);
  }).catch(function(){ window.location.href = url; });
}

function kpi(k, v, s){ return '<div class="kpi"><div class="k">' + esc(k) + '</div><div class="v">' + esc(v) + '</div><div class="s">' + esc(s||'') + '</div></div>'; }

function loadDiag(){
  $('diag_ts').textContent = 'Updated ' + new Date().toLocaleTimeString();
  fetch('/api/health', {headers: authHdrs()}).then(function(r){
    if(!r.ok) return r.text().then(function(t){ throw new Error('HTTP ' + r.status + ': ' + t); });
    return r.json();
  }).then(function(h){
    $('health_err').classList.add('hidden');
    var g = '';
    g += kpi('DRAM0 Free', fmtBytes(h.dram_free), 'Largest: ' + fmtBytes(h.dram_largest));
    g += kpi('PSRAM Free', fmtBytes(h.psram_free), 'Log HWM: ' + fmtBytes(h.ring_hwm));
    g += kpi('I2C Errors', 'I2C0:' + h.i2c0_err + ' I2C1:' + h.i2c1_err, 'SD Log: ' + (h.sd_log ? 'ACTIVE' : 'OFF'));
    g += kpi('Boot / Crash', 'boot=' + h.boot_n + ' abn=' + h.abn_n, 'Seq: ' + h.log_seq + ' Drop: ' + h.drop_dbg + '/' + h.drop_evt);
    g += kpi('Clock / Uptime', Math.floor((h.up_ms||0)/1000) + ' s', (h.utc||'') + ' (' + (h.tz||'') + ')');
    g += kpi('Tasks HWM', h.tasks ? 'Active' : '-', h.tasks || 'n/a');
    $('kpi_grid').innerHTML = g;
  }).catch(function(e){
    $('health_err').textContent = 'Health error: ' + e.message;
    $('health_err').classList.remove('hidden');
  });

  fetch('/api/logs?n=120', {headers: authHdrs()}).then(function(r){
    if(!r.ok) return r.text().then(function(t){ throw new Error('HTTP ' + r.status + ': ' + t); });
    return r.text();
  }).then(function(txt){
    S.rawLogs = txt || '';
    renderLogs();
  }).catch(function(e){ $('log_pre').textContent = 'Log fetch failed: ' + e.message; });
}

function setLogCat(cat){ S.logCat = cat; renderLogs(); }
function renderLogs(){
  var q = ($('log_q').value || '').trim().toLowerCase();
  var lines = S.rawLogs.split('\n').filter(function(l){
    if(!l) return false;
    if(S.logCat && l.indexOf(S.logCat) < 0) return false;
    if(q && l.toLowerCase().indexOf(q) < 0) return false;
    return true;
  });
  $('log_pre').textContent = lines.length ? lines.join('\n') : '(no matching log lines)';
}
function toggleAutoDiag(){
  if(S.diagTimer){ clearInterval(S.diagTimer); S.diagTimer = null; }
  if($('auto_diag').checked) S.diagTimer = setInterval(loadDiag, 3000);
}

function inspectOtaBin(file){
  S.otaFile = file || null;
  S.otaCompat = false;
  $('ota_go').disabled = true;
  var sc = $('ota_scan');
  if(!file){ sc.classList.add('hidden'); return; }
  sc.className = 'banner b-info';
  sc.textContent = 'Scanning ' + file.name + ' (' + fmtBytes(file.size) + ')...';
  sc.classList.remove('hidden');

  file.arrayBuffer().then(function(ab){
    var u8 = new Uint8Array(ab);
    if(u8.length < 40 || u8[0] !== 0xE9){
      sc.className = 'banner b-err';
      sc.textContent = 'BLOCKED: Not a valid ESP32 firmware image (missing 0xE9 header magic).';
      return;
    }
    var magic = (u8[0x20] | (u8[0x21]<<8) | (u8[0x22]<<16) | (u8[0x23]<<24)) >>> 0;
    if(magic !== 0xABCD5432){
      sc.className = 'banner b-err';
      sc.textContent = 'BLOCKED: Invalid esp_app_desc magic at offset 0x20 (got 0x' + magic.toString(16) + ').';
      return;
    }
    var txt = new TextDecoder('latin1').decode(u8);
    var re = /FIC_APP_TAG:APP=([A-Za-z0-9._+-]+);BOARD=([A-Za-z0-9._+-]+);FW=([A-Za-z0-9._+-]+)\n/g;
    var m, found = null, matched = null;
    var expApp = S.info ? S.info.app : '', expBrd = S.info ? S.info.board : '';
    while((m = re.exec(txt)) !== null){
      found = {app: m[1], board: m[2], fw: m[3]};
      if(m[1] === expApp && m[2] === expBrd){ matched = found; break; }
    }
    if(matched && S.info && S.info.ota_ready && !S.info.write_locked){
      S.otaCompat = true;
      $('ota_go').disabled = false;
      sc.className = 'banner b-ok';
      sc.textContent = 'COMPATIBLE: APP=' + matched.app + ' | BOARD=' + matched.board + ' | NEW FW=' + matched.fw;
    } else if(!found){
      sc.className = 'banner b-err';
      sc.textContent = 'BLOCKED: Missing FIC_APP_TAG in binary (expected APP=' + expApp + ';BOARD=' + expBrd + ').';
    } else if(!matched){
      sc.className = 'banner b-err';
      sc.textContent = 'BLOCKED TARGET MISMATCH: Binary is APP=' + found.app + ';BOARD=' + found.board + ';FW=' + found.fw + ', device requires APP=' + expApp + ';BOARD=' + expBrd + '.';
    } else {
      sc.className = 'banner b-warn';
      sc.textContent = 'Tag matches (' + matched.fw + '), but device OTA is disabled or write-locked.';
    }
  });
}

function startOta(){
  if(!S.otaFile || !S.otaCompat) return;
  if(!confirm('Flash ' + S.otaFile.name + ' over Wi-Fi and reboot device?')) return;
  $('ota_go').disabled = true;
  $('ota_bar').style.width = '0%';
  $('ota_status').textContent = 'Uploading firmware...';

  var fd = new FormData();
  fd.append('firmware', S.otaFile, S.otaFile.name);
  var xhr = new XMLHttpRequest();
  xhr.open('POST', '/api/ota', true);
  var tok = getTok();
  if(tok) xhr.setRequestHeader('X-FIC-Token', tok);
  xhr.upload.onprogress = function(ev){
    if(ev.lengthComputable){
      var p = (ev.loaded * 100 / ev.total);
      $('ota_bar').style.width = p.toFixed(1) + '%';
      $('ota_status').textContent = 'Uploading: ' + p.toFixed(1) + '% (' + fmtBytes(ev.loaded) + ' / ' + fmtBytes(ev.total) + ')';
    }
  };
  xhr.onload = function(){
    var d = {};
    try{ d = JSON.parse(xhr.responseText); }catch(e){}
    if(xhr.status === 200 && d.ok){
      $('ota_bar').style.width = '100%';
      $('ota_status').textContent = 'Flash OK (' + fmtBytes(d.bytes) + '). Device rebooting -- waiting for reconnect...';
      toast('OTA flash succeeded! Waiting for device reboot...', 'b-ok');
      waitReconnect(0);
    } else {
      $('ota_status').textContent = 'OTA rejected (' + xhr.status + '): ' + (d.error || xhr.responseText);
      toast('OTA failed: ' + (d.error || xhr.status), 'b-err');
      $('ota_go').disabled = false;
    }
  };
  xhr.onerror = function(){
    $('ota_status').textContent = 'Network error during OTA upload.';
    $('ota_go').disabled = false;
  };
  xhr.send(fd);
}

function waitReconnect(attempt){
  if(attempt > 20){
    $('ota_status').textContent = 'Reboot complete -- reconnect manually if IP changed.';
    return;
  }
  setTimeout(function(){
    fetch('/api/health', {headers: authHdrs()}).then(function(r){ return r.ok ? r.json() : Promise.reject(); })
    .then(function(h){
      $('ota_status').textContent = 'Device back online! FW=' + h.fw + ' | boot_n=' + h.boot_n + ' | abn_n=' + h.abn_n;
      toast('Device rebooted cleanly to FW ' + h.fw, 'b-ok');
      loadInfo();
    }).catch(function(){ waitReconnect(attempt + 1); });
  }, attempt === 0 ? 3500 : 1500);
}

function sendCmdInput(){
  var c = ($('cmd_in').value || '').trim();
  if(!c) return;
  $('cmd_in').value = '';
  runCmd(c);
}
function runCmd(cmd){
  var out = $('cmd_out');
  out.textContent += '\n> ' + cmd + '\n';
  var hdrs = authHdrs();
  hdrs['Content-Type'] = 'text/plain';
  fetch('/api/cmd', {method: 'POST', headers: hdrs, body: cmd})
  .then(function(r){ return r.text().then(function(t){ return {st: r.status, t: t}; }); })
  .then(function(res){
    out.textContent += '[' + res.st + '] ' + res.t + '\n';
    out.scrollTop = out.scrollHeight;
  }).catch(function(e){ out.textContent += '[ERR] ' + e.message + '\n'; });
}

loadInfo().then(loadFiles);
</script>
</body>
</html>
)FIC_SPA";

} // namespace

const char *fic_web_get_spa_html_progmem(size_t *len_out)
{
    if (len_out != nullptr) {
        *len_out = sizeof(kPortalSpaHtml) - 1U;
    }
    return kPortalSpaHtml;
}

String fic_web_render_portal_page(const FicWebPortalCfg_t *cfg)
{
    (void)cfg;
    return String(FPSTR(kPortalSpaHtml));
}

String fic_web_render_view_image_page(const String &path, const String &filename, const String &fs_type)
{
    String stem = filename.endsWith(".bmp") ? filename.substring(0, filename.length() - 4) : filename;
    String html = "<!DOCTYPE html><html><head><meta charset='utf-8'><meta name='viewport' content='width=device-width, initial-scale=1'><title>View Image</title></head><body style='background:#12181b;color:white;text-align:center;font-family:sans-serif;padding:20px;'>";
    html += "<h2 style='color:#00ffaa;'>" + filename + "</h2>";
    html += "<button onclick='dl()' style='padding:12px 24px;font-size:16px;background:#00d8ff;color:#000;font-weight:bold;border:none;border-radius:6px;cursor:pointer;'>Save Securely as PNG</button>";
    html += "<p style='color:#94a3b8;font-size:13px;margin-top:10px;margin-bottom:20px;'>Converts internal BMP to PNG via client browser to bypass HTTP download warnings.</p>";
    html += "<img id='img' src='/download?fs=" + fs_type + "&file=" + path + "' style='max-width:100%; border:2px solid #334; border-radius:8px;'><br><br>";
    html += "<script>function dl(){";
    html += "var img = document.getElementById('img');";
    html += "var c = document.createElement('canvas'); c.width = img.naturalWidth; c.height = img.naturalHeight;";
    html += "c.getContext('2d').drawImage(img, 0, 0);";
    html += "var a = document.createElement('a'); a.download = '" + stem + ".png';";
    html += "a.href = c.toDataURL('image/png'); a.click();";
    html += "}</script></body></html>";
    return html;
}
