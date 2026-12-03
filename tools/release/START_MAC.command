#!/bin/sh
# Double-click to start Quillpenny on macOS.
cd "$(dirname "$0")" || exit 1
mkdir -p data logs models runtime
# Downloaded programs are quarantined by macOS; this package is unsigned, so allow this folder explicitly.
xattr -dr com.apple.quarantine . 2>/dev/null
echo "Quillpenny: open the address printed below in your browser."
./quillpenny-server . data/ledger.db 8765
