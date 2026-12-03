# Compatibility entry point. The startup script now runs the validated bootstrap
# in the background so a stalled download never prevents Quillpenny from opening.
Write-Host 'Run START_QUILLPENNY.bat with a GGUF in models/ to initialize AI automatically.'
Write-Host 'For diagnostics, inspect logs/ai-runtime.log.'
