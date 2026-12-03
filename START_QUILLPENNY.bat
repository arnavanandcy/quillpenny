@echo off
setlocal EnableExtensions
cd /d "%~dp0"
if not exist "data" mkdir "data"
if not exist "models" mkdir "models"
if not exist "runtime" mkdir "runtime"
if not exist "logs" mkdir "logs"
title Quillpenny - Finance Engine

echo [QUILLPENNY] Starting finance workspace. AI setup runs separately.
if exist "quillpenny-server.exe" del /q "quillpenny-server.exe"
(
  where gcc >nul 2>nul
  if errorlevel 1 (
    echo [ERROR] MinGW-w64 GCC not found. The development build requires GCC.
    echo [ERROR] The finance server was not compiled. No files were downloaded.
    pause
    exit /b 1
  )
  echo [QUILLPENNY] Compiling native C backend...
  gcc -std=c11 -O2 -Ivendor src\main.c src\platform.c src\config.c src\util.c src\jsonfield.c src\db.c src\response.c src\sha512.c src\gpay.c src\parse.c src\ai.c src\ai_jobs.c src\store.c src\jobs.c src\life.c src\pdf.c src\api.c src\http.c vendor\winsqlite3_bridge.c -o quillpenny-server.exe -lws2_32
  if errorlevel 1 (
    echo [ERROR] Native C compilation failed. See errors above.
    pause
    exit /b 1
  )
)
if not exist "runtime\poppler\pdftotext.exe" (
  echo [QUILLPENNY] Setting up optional PDF extractor in background...
  start "" /min powershell.exe -NoProfile -ExecutionPolicy Bypass -File "tools\install_poppler.ps1"
)
echo [QUILLPENNY] Finance server will open without loading the model.
echo [QUILLPENNY] To use AI, open Insights and click Start offline AI.
echo [QUILLPENNY] Opening finance workspace...
quillpenny-server.exe . data\ledger.db 8765
set "RESULT=%ERRORLEVEL%"
echo [QUILLPENNY] Finance server exited with code %RESULT%.
if not "%RESULT%"=="0" pause
exit /b %RESULT%
