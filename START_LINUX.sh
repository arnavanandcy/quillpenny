#!/bin/sh
cd "$(dirname "$0")" || exit 1
mkdir -p data
if [ ! -x ./quillpenny-server ]; then
  echo "Building Quillpenny with local SQLite3 development library..."
  make || exit 1
fi
./quillpenny-server . data/ledger.db 8765
