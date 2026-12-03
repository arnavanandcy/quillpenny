@echo off
setlocal EnableExtensions
cd /d "%~dp0"
if not exist "data" mkdir "data"
if not exist "models" mkdir "models"
if not exist "runtime" mkdir "runtime"
if not exist "logs" mkdir "logs"
title Quillpenny

echo [QUILLPENNY] Starting. This package contains the ready-built program; no compiler is needed.
if not exist "quillpenny-server.exe" (
  echo [ERROR] quillpenny-server.exe is missing. Download the package again and check its checksum.
  pause
  exit /b 1
)
if not exist "runtime\poppler\pdftotext.exe" (
  echo [QUILLPENNY] Setting up the optional PDF reader in the background...
  start "" /min powershell.exe -NoProfile -ExecutionPolicy Bypass -File "tools\install_poppler.ps1"
)
echo [QUILLPENNY] The workspace opens in your browser. For AI, see Settings.
quillpenny-server.exe . data\ledger.db 8765
set "RESULT=%ERRORLEVEL%"
echo [QUILLPENNY] Quillpenny exited with code %RESULT%.
if not "%RESULT%"=="0" pause
exit /b %RESULT%
