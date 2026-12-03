$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$target = Join-Path $root 'runtime\poppler'
$logDir = Join-Path $root 'logs'
New-Item -ItemType Directory -Force -Path $target,$logDir | Out-Null
$log = Join-Path $logDir 'pdf-runtime.log'
function WriteLog([string]$s) { Add-Content -LiteralPath $log -Value "[$(Get-Date -Format 's')] $s" }
try {
  if (Test-Path (Join-Path $target 'pdftotext.exe')) { WriteLog 'Poppler already installed.'; exit 0 }
  WriteLog 'Discovering Poppler Windows distribution.'
  $headers = @{ 'User-Agent' = 'Quillpenny-PDF-Bootstrap'; 'Accept' = 'application/vnd.github+json' }
  $release = Invoke-RestMethod -Uri 'https://api.github.com/repos/oschwartz10612/poppler-windows/releases/latest' -Headers $headers -TimeoutSec 30
  $asset = @($release.assets | Where-Object { $_.name -match '^Release-.*\.zip$' -and $_.size -gt 1000000 } | Select-Object -First 1)
  if ($asset.Count -eq 0) { throw 'No Windows Poppler ZIP was found in the release assets.' }
  $stage = Join-Path $env:TEMP ('ledger-poppler-' + [guid]::NewGuid().ToString('N'))
  New-Item -ItemType Directory -Force -Path $stage | Out-Null
  try {
    $archive = Join-Path $stage 'poppler.zip'
    WriteLog "Downloading $($asset[0].name)"
    Invoke-WebRequest -Uri $asset[0].browser_download_url -OutFile $archive -UseBasicParsing -TimeoutSec 900
    if ((Get-Item $archive).Length -lt 1000000) { throw 'Poppler archive is too small.' }
    Expand-Archive -LiteralPath $archive -DestinationPath (Join-Path $stage 'extracted') -Force
    $exe = @(Get-ChildItem (Join-Path $stage 'extracted') -Recurse -File -Filter pdftotext.exe | Select-Object -First 1)
    if ($exe.Count -ne 1) { throw 'Downloaded archive does not contain pdftotext.exe.' }
    Copy-Item -Path (Join-Path $exe[0].DirectoryName '*') -Destination $target -Recurse -Force
    if (-not (Test-Path (Join-Path $target 'pdftotext.exe'))) { throw 'Poppler extraction failed.' }
    WriteLog 'Poppler installed successfully.'
  } finally { Remove-Item -LiteralPath $stage -Recurse -Force -ErrorAction SilentlyContinue }
} catch { WriteLog "ERROR: $($_.Exception.Message)"; exit 1 }
