#!/bin/sh
# Starts a local llama.cpp server for Quillpenny on Linux and macOS.
# Quillpenny runs this when you press "Start offline AI". It can also be run by hand.
#
# Needs: one .gguf file in models/ and a llama-server program, either in runtime/ or on your PATH.
#   macOS:  brew install llama.cpp
#   Linux:  build or download llama.cpp from https://github.com/ggml-org/llama.cpp and put llama-server in runtime/ or on PATH.
# Optional settings (environment variables): QUILLPENNY_PORT (8766), QUILLPENNY_CONTEXT (8192), QUILLPENNY_THREADS, QUILLPENNY_GPU_LAYERS.

cd "$(dirname "$0")/.." || exit 1
ROOT=$(pwd)
LOGS="$ROOT/logs"
mkdir -p "$LOGS"
PORT=${QUILLPENNY_PORT:-8766}
CTX=${QUILLPENNY_CONTEXT:-8192}

state() { printf '{"state":"%s","message":"%s"}\n' "$1" "$2" > "$LOGS/ai-state.json"; }
log() { printf '%s %s\n' "$(date '+%Y-%m-%d %H:%M:%S')" "$*" >> "$LOGS/ai-runtime.log"; }
fail() { log "FAILED: $*"; state failed "$*"; exit 1; }

case "$PORT" in ''|*[!0-9]*) fail "QUILLPENNY_PORT must be a number." ;; esac
case "$CTX" in ''|*[!0-9]*) fail "QUILLPENNY_CONTEXT must be a number." ;; esac

log "AI bootstrap started."
state starting "Checking local model and runtime..."

MODEL=${QUILLPENNY_MODEL:-}
if [ -z "$MODEL" ]; then
  for f in "$ROOT"/models/*.gguf; do [ -f "$f" ] && MODEL=$f && break; done
fi
[ -n "$MODEL" ] && [ -f "$MODEL" ] || fail "No GGUF model found in models/. Place your model there first."

if [ -x "$ROOT/runtime/llama-server" ]; then SERVER="$ROOT/runtime/llama-server"
else SERVER=$(command -v llama-server 2>/dev/null); fi
[ -n "$SERVER" ] || fail "llama-server not found. Install llama.cpp (macOS: brew install llama.cpp) or put llama-server in runtime/."

cores=$(nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 4)
threads=$((cores / 2)); [ "$threads" -lt 2 ] && threads=2; [ "$threads" -gt 4 ] && threads=4
case "${QUILLPENNY_THREADS:-}" in ''|*[!0-9]*) ;; *) threads=$QUILLPENNY_THREADS ;; esac

set -- -m "$MODEL" --host 127.0.0.1 --port "$PORT" -c "$CTX" -np 1 -t "$threads" -tb "$threads" -b 256 -ub 256
case "${QUILLPENNY_GPU_LAYERS:-}" in ''|*[!0-9]*) ;; *) set -- "$@" -ngl "$QUILLPENNY_GPU_LAYERS" ;; esac

log "Starting: $SERVER"
log "Model: $MODEL"
log "Context tokens: $CTX; parallel slots: 1; threads: $threads."
state loading "Loading local GGUF model..."
nohup nice -n 10 "$SERVER" "$@" > "$LOGS/llama-stdout.log" 2> "$LOGS/llama-stderr.log" < /dev/null &
PID=$!
echo "$PID" > "$LOGS/llama.pid"
log "Inference process started (PID $PID). Waiting for readiness on port $PORT."

probe() {
  if command -v curl >/dev/null 2>&1; then curl -fsS --max-time 2 "http://127.0.0.1:$PORT/health" 2>/dev/null
  elif command -v wget >/dev/null 2>&1; then wget -qO- --timeout=2 "http://127.0.0.1:$PORT/health" 2>/dev/null
  else return 2; fi
}
command -v curl >/dev/null 2>&1 || command -v wget >/dev/null 2>&1 || fail "curl or wget is needed to check that the model is ready."

i=0
while [ "$i" -lt 150 ]; do
  if ! kill -0 "$PID" 2>/dev/null; then fail "The model server stopped while loading. See logs/llama-stderr.log."; fi
  out=$(probe) && case "$out" in *ok*|*ready*) log "AI READY: local model is serving requests."; state ready "Local AI model ready."; exit 0 ;; esac
  i=$((i + 1)); sleep 2
done
fail "The model did not become ready in time. See logs/llama-stderr.log."
