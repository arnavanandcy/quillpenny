param([string]$ModelPath)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$runtime = Join-Path $root 'runtime'
$logDir = Join-Path $root 'logs'
New-Item -ItemType Directory -Force -Path $runtime,$logDir | Out-Null
$log = Join-Path $logDir 'ai-runtime.log'
$stateFile = Join-Path $logDir 'ai-state.json'
function State([string]$state,[string]$message) {
  @{ state=$state; message=$message } | ConvertTo-Json -Compress | Set-Content -LiteralPath $stateFile -Encoding UTF8
}
function Log([string]$message) {
  $line = "[$(Get-Date -Format 'yyyy-MM-dd HH:mm:ss')] $message"
  Add-Content -LiteralPath $log -Value $line -Encoding UTF8
  Write-Host $line
}
function Get-LocalServer {
  $servers = @(Get-ChildItem -LiteralPath $runtime -Filter 'llama-server.exe' -Recurse -File -ErrorAction SilentlyContinue)
  if ($servers.Count -eq 0) { return $null }
  return $servers[0].FullName
}
function Install-Runtime {
  # GitHub's /releases/latest may point at a release without binaries.
  # Discover an actual release asset, not a guessed tag or filename.
  $headers = @{ 'User-Agent' = 'Quillpenny-LocalRuntimeBootstrap'; 'Accept' = 'application/vnd.github+json' }
  State 'downloading' 'Finding a compatible Windows llama.cpp runtime...'; Log 'Looking for a published Windows x64 CPU runtime asset on GitHub...'
  $releases = Invoke-RestMethod -Uri 'https://api.github.com/repos/ggml-org/llama.cpp/releases?per_page=30' -Headers $headers -TimeoutSec 35
  $asset = $null
  foreach ($release in @($releases)) {
    if ($release.draft) { continue }
    $candidates = @($release.assets | Where-Object { $_.name -match '^llama-.*-bin-win-cpu-x64\.zip$' -and $_.size -gt 1000000 })
    if ($candidates.Count -gt 0) { $asset = $candidates[0]; break }
  }
  if ($null -eq $asset) { throw 'No compatible CPU x64 ZIP asset was found in the 30 most recent releases. Please inspect the GitHub releases page.' }
  Log "Selected release asset: $($asset.name) ($([math]::Round($asset.size / 1MB,1)) MB)"
  $stage = Join-Path $env:TEMP ('ledger-runtime-' + [guid]::NewGuid().ToString('N'))
  New-Item -ItemType Directory -Force -Path $stage | Out-Null
  try {
    $archive = Join-Path $stage 'runtime.zip'
    State 'downloading' 'Downloading llama.cpp runtime; the finance workspace remains usable.'; Log 'Downloading runtime. This may take several minutes; the finance workspace is already available.'
    Invoke-WebRequest -Uri $asset.browser_download_url -OutFile $archive -UseBasicParsing -TimeoutSec 900
    $file = Get-Item -LiteralPath $archive
    if ($file.Length -lt 1000000) { throw "Downloaded file is too small ($($file.Length) bytes)." }
    $stream = [IO.File]::OpenRead($archive)
    try { $sig = New-Object byte[] 4; [void]$stream.Read($sig,0,4) } finally { $stream.Dispose() }
    if ($sig[0] -ne 80 -or $sig[1] -ne 75) { throw 'Download is not a ZIP archive (missing PK signature).' }
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $zip = [IO.Compression.ZipFile]::OpenRead($archive)
    try {
      foreach ($entry in $zip.Entries) {
        $name = $entry.FullName.Replace('\','/')
        if ($name.StartsWith('/') -or $name -match '(^|/)\.\.(/|$)' -or $name -match '^[A-Za-z]:') { throw "Unsafe archive path: $name" }
      }
    } finally { $zip.Dispose() }
    $extract = Join-Path $stage 'extract'
    Expand-Archive -LiteralPath $archive -DestinationPath $extract -Force
    $servers = @(Get-ChildItem -LiteralPath $extract -Filter 'llama-server.exe' -Recurse -File)
    if ($servers.Count -ne 1) { throw "Expected exactly one llama-server.exe, found $($servers.Count)." }
    $source = $servers[0].DirectoryName
    Copy-Item -Path (Join-Path $source '*') -Destination $runtime -Recurse -Force
    if (-not (Get-LocalServer)) { throw 'Extraction completed without llama-server.exe.' }
    Log 'Runtime downloaded and installed.'
  } finally { Remove-Item -LiteralPath $stage -Recurse -Force -ErrorAction SilentlyContinue }
}
try {
  Log 'AI bootstrap started.'; State 'starting' 'Checking local model and runtime...'
  if (-not $ModelPath) {
    $models = @(Get-ChildItem -LiteralPath (Join-Path $root 'models') -Filter '*.gguf' -File -ErrorAction SilentlyContinue)
    if ($models.Count -eq 0) { throw 'No GGUF model found in models/. Place your model there first.' }
    $ModelPath = $models[0].FullName
  }
  if (-not (Test-Path -LiteralPath $ModelPath -PathType Leaf)) { throw "Model not found: $ModelPath" }
  $server = Get-LocalServer
  if (-not $server) {
    Install-Runtime
    $server = Get-LocalServer
  }
  if (-not $server) { throw 'No llama-server.exe available after runtime setup.' }
  # Keep all bundled DLLs discoverable, including those alongside the server.
  $env:PATH = (Split-Path -Parent $server) + ';' + $runtime + ';' + $env:PATH
  Log "Starting: $server"
  Log "Model: $ModelPath"
  State 'loading' 'Loading local GGUF model...'; Log 'Loading model with available acceleration.'
  $stdout = Join-Path $logDir 'llama-stdout.log'
  $stderr = Join-Path $logDir 'llama-stderr.log'
  # Start-Process does not interpret llama.cpp informational stderr as a PowerShell exception.
  # GPU layer count is configurable. A CPU-only binary will not offload layers.
  # Set QUILLPENNY_GPU_LAYERS=0 for CPU or a smaller value for partial offload.
  # V7.9: a CPU-only runtime ignores -ngl, and forcing 99 layers on a CUDA runtime would try to place the whole
  # 9B model into a 4 GB card. Without an explicit QUILLPENNY_GPU_LAYERS override: CPU runtime -> 0 layers;
  # CUDA runtime -> do not pass -ngl and let llama.cpp choose what fits.
  $cudaRuntime = @(Get-ChildItem -LiteralPath $runtime -Filter 'ggml-cuda*.dll' -Recurse -File -ErrorAction SilentlyContinue).Count -gt 0
  $layers = $null
  if ($env:QUILLPENNY_GPU_LAYERS -match '^\d{1,3}$') { $layers = [int]$env:QUILLPENNY_GPU_LAYERS }
  elseif (-not $cudaRuntime) { $layers = 0 }
  # Single-user demonstration: reserve one context slot instead of four 2048-token slots.
  # 8192 is a starting context, not a guarantee that every statement fits.
  $context = 8192
  $port = 8766
  if ($env:QUILLPENNY_PORT -match '^\d{1,5}$') { $port = [int]$env:QUILLPENNY_PORT }
  if ($env:QUILLPENNY_CONTEXT -match '^\d{4,5}$') { $context = [int]$env:QUILLPENNY_CONTEXT }
  $args = @('-m', ('"' + $ModelPath + '"'), '--host', '127.0.0.1', '--port', "$port", '-c', "$context", '-np', '1')
  if ($null -ne $layers) { $args += @('-ngl', "$layers") }
  # V7.9.1: leave CPU headroom so Windows stays responsive while the model runs.
  $cores = [Environment]::ProcessorCount
  $threads = [Math]::Max(2, [Math]::Min(4, [int][Math]::Floor($cores / 2)))
  if ($env:QUILLPENNY_THREADS -match '^\d{1,2}$') { $threads = [int]$env:QUILLPENNY_THREADS }
  $args += @('-t', "$threads", '-tb', "$threads", '-b', '256', '-ub', '256')
  Log "Context tokens: $context; parallel slots: 1. GPU acceleration requires a CUDA-enabled runtime."
  if ($cudaRuntime) { Log "CUDA backend DLL found. GPU layers: $(if ($null -ne $layers) { $layers } else { 'automatic (llama.cpp decides what fits)' }). Verify real offload in llama-stderr.log." }
  else { Log 'No ggml-cuda DLL in runtime/: this is a CPU-only llama.cpp build. The GPU will NOT be used; expect slow statement AI (minutes). Statement parsing itself does not need the model.' }
  $proc = Start-Process -FilePath $server -ArgumentList $args -WorkingDirectory (Split-Path -Parent $server) -RedirectStandardOutput $stdout -RedirectStandardError $stderr -PassThru -WindowStyle Hidden
  try { $proc.PriorityClass = [System.Diagnostics.ProcessPriorityClass]::BelowNormal } catch { }
  try { Set-Content -LiteralPath (Join-Path $logDir 'llama.pid') -Value $proc.Id -Encoding ascii } catch { }
  Log "Inference process started (PID $($proc.Id)). Waiting for readiness at http://127.0.0.1:$port/health"
  $ready = $false
  for ($i=0; $i -lt 180; $i++) {
    if ($proc.HasExited) { throw "Inference process exited (code $($proc.ExitCode)). Check logs/llama-stderr.log." }
    try {
      $health = Invoke-RestMethod -Uri "http://127.0.0.1:$port/health" -TimeoutSec 2
      if ($health.status -eq 'ok') { $ready = $true; break }
    } catch { }
    Start-Sleep -Seconds 1
  }
  if ($ready) { State 'ready' 'Local AI model ready.'; Log 'AI READY: local model is serving requests.' }
  else { State 'failed' 'Model readiness timed out. Inspect logs/llama-stderr.log.'; Log 'Model still loading or health check timed out. Inspect logs/llama-stderr.log.' }

} catch {
  State 'failed' $_.Exception.Message
  Log "ERROR: $($_.Exception.Message)"
  Log 'The financial application remains usable. For a manual fallback, put llama-server.exe and all matching DLLs into runtime/.'
  Start-Sleep -Seconds 12
  exit 1
}
