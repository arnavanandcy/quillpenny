# AI features

The AI is optional. Without it everything else works.

## Setup

1. Put one GGUF model file in `models/`.
2. Start it with **Insights → Start offline AI**, or tick "Use the offline AI for categories and unfamiliar layouts" when importing.
3. On Windows the first start downloads the llama.cpp runtime into `runtime/`. You can also place `llama-server.exe` and its DLLs there yourself.
4. On Linux and macOS, `tools/start_ai.sh` does the same job (first `.gguf` in `models/`, `llama-server` from `runtime/` or your PATH, port and context from Settings, `-t` threads, low priority, pid in `logs/llama.pid`, progress in `logs/ai-state.json`). It does not download anything: install llama.cpp yourself (macOS: `brew install llama.cpp`). Environment variables `QUILLPENNY_PORT`, `QUILLPENNY_CONTEXT`, `QUILLPENNY_THREADS`, `QUILLPENNY_GPU_LAYERS` and `QUILLPENNY_MODEL` (a full model path) override the defaults.

`tools/start_ai.ps1` finds the model and the runtime, starts `llama-server` on `127.0.0.1:8766` (context 8192, one parallel slot, a few CPU threads, lower priority), records its process id in `logs/llama.pid`, and waits for `/health`. A CUDA build of llama.cpp is detected automatically; environment variables can override layers, context and threads. Progress and errors are written to `logs/ai-state.json` and `logs/ai-runtime.log`.

## Using another server

**Settings → AI server** sets the address (`localhost` or an IPv4 address), port, context size and an optional API key; settings are stored in `data/ai_settings.json` (not in the repository). Any OpenAI-compatible server that offers `/v1/chat/completions` works; llama.cpp is detected through `/health`, other servers through `/v1/models`. **Test connection** shows whether the server answers and which model it reports, then runs a **model self-test**: the model reads one short statement line and must answer with valid JSON with the right date and amount. The result says whether the model passed, got a value wrong, or did not return JSON at all (too weak); nothing is saved. **Run model self-test** repeats it at any time. The Start button only starts the local model, so it is disabled for remote servers. The context size is passed to the local model the next time it is started. **Answer length** (Normal, Longer, Longest) multiplies the answer limit of every request by 1, 2 or 4; raise it for models that write long reasoning before the answer. Requests ask the model not to think (`enable_thinking: false`); a server that rejects that field with an error gets the request again without it, and the app remembers this until the settings change. Traffic is plain HTTP (no TLS), so use remote servers only on a trusted network.

## What the AI does

| Task | Result |
|---|---|
| Category suggestions for rows still marked "Other" | One of eight categories |
| Reading an unfamiliar statement layout (only when the parser finds no rows) | Rows that always wait for your approval |
| Short summary of your finances on Insights | Text grounded in totals computed by the C code |

## Safeguards

- The model never changes an amount, a date or income versus expense.
- Answers must be JSON in a fixed shape; categories must come from the fixed list and ids must be ones that were sent.
- Rows read by the model must have their amount and date in the source text, otherwise they are dropped.
- Verified rows are saved before any AI call.
- Requests are small (12 rows per call), time-limited and stop after repeated failures; cancel always works.
- Only one AI job runs at a time.
- The model server listens on `127.0.0.1` only.

## Notes

Requests use the OpenAI-compatible `/v1/chat/completions` route with temperature 0 and thinking disabled, so models that follow instructions and return JSON work best.
