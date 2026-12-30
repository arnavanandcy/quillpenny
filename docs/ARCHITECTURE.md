# Architecture

```
Browser (HTML, CSS, JavaScript)
   | HTTP + JSON on 127.0.0.1:8765, session token on every call except /api/health
C server (src/main.c, src/http.c)
   |  accept loop  ->  queue  ->  pool of 8 worker threads (each with its own SQLite connection and buffers)
   |                                   |
   |                                   +-- SQLite (data/ledger.db, WAL mode)
   +-- import worker thread (src/jobs.c) -- pdftotext (Poppler), separate process
   +-- AI job thread (src/ai_jobs.c) ------ AI server on 127.0.0.1:8766 (optional, any OpenAI-compatible server)
   +-- watchdog thread (src/life.c): stops everything when the page closes
```

## Source files

Each module is a `.c` and `.h` pair. `src/app.h` includes every module header in dependency order; every `.c` file includes it.

| Module | Role |
|---|---|
| `main.c` | Start-up: arguments, token, database, listening socket |
| `platform` | Operating-system layer: system headers, threads, mutexes, sleep, directories (Windows and POSIX) |
| `config` | Folders, port and the per-launch session token |
| `util` | JSON escaping, money (`minor`), dates, base64, secure random bytes |
| `jsonfield` | Hardened JSON field reader used for request bodies and settings files |
| `db` | SQLite connection per thread, base schema |
| `response` | Per-thread JSON response buffer (`add`, `error`, `ok` are short names for `resp_*`) |
| `sha512` | SHA-512 file fingerprint (the `doc_hash` stored with each import) |
| `gpay` | Google Pay and FamX readers (kept so existing row ids stay stable) |
| `parse` | Provider-neutral statement parser: dates, amounts, columns, running balance, reconciliation, direction, category rules |
| `formats` | OFX, QFX, QIF, MT940 and CAMT readers |
| `store` | Schema migration with backup, atomic commit, review queue, bulk approve, undo |
| `ai` | AI server settings, HTTP client, probe, chat |
| `ai_jobs` | Background AI jobs: reports and statement interpretation |
| `jobs` | Durable import job queue, worker thread, PDF extraction, AI steps |
| `life` | Lifecycle: ping, goodbye and quit; shuts down the app and the model |
| `prefs` | Currency, locale, language, theme and date order (`/api/prefs`) |
| `accounts` | Bank accounts, balances from statements, minimum balance costs |
| `ask` | The suggested questions: calculates the facts, hands finished sentences to the model |
| `export` | CSV, JSON and Excel export; backup and restore |
| `redact` | Hides personal details in statement text |
| `ocr`, `proc` | OCR for scanned PDFs; runs helper programs without a shell |
| `sbuf` | Growable buffer for responses of any size |
| `pdf` | PDF text extraction through Poppler |
| `api` | The `/api/` routes |
| `http` | Request parsing, Host, Origin and token checks, worker pool, static files |
| `vendor/winsqlite3_bridge.c` | Lets the Windows build call the system `winsqlite3.dll` |
| `web/index.html`, `style.css` | Page shell and styling |
| `web/i18n.js`, `web/lang/` | Interface language |
| `web/theme.js`, `web/money.js` | Theme before first paint; money formatting |
| `web/features.js` | Preferences, export, backup, questions, redaction, first-run setup, dialogs |
| `web/accounts.js` | Accounts page and account choices in forms |
| `web/app.js` | Application state, screens, forms, charts, budgets, settings |
| `web/import_jobs.js` | Import job card, polling, review table, history, keep-alive and Quit |
| `tools/*.ps1`, `tools/start_ai.sh` | Start the AI model; install Poppler; build release packages |

## Threads and shared state

- Thread-local (one copy per thread): the database connection `db`, the response buffer, and the parser scratch tables. Two requests can never overwrite each other's data.
- Shared and guarded: the import lock (`uni_lock`, one import at a time) and the AI settings and job state.
- A worker that stalls (for example a client that connects and sends nothing) is cut off after 30 seconds; the other seven keep serving.

## Principles

- Money is an integer number of minor units. Only income, expense and refund affect totals.
- The server is the authority. The browser validates for convenience; the C code validates again.
- Importing is all-or-nothing: one SQL transaction per import, with stable row ids so repeated imports add nothing.
- Anything the parser cannot verify waits for the user.
- Optional parts (PDF tool, AI model) fail softly: the rest of the app keeps working.

## Security

Loopback-only socket, per-launch token and Origin check for changes, prepared statements, escaped output (`esc()` in the browser and JSON/HTML escaping in C), path-traversal guard for static files, size limits, `%PDF-` signature check on uploads.
