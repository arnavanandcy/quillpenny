# Changelog

## 1.2.0
**Worldwide**
- 147 currencies instead of 20: every currency in general use with two or no decimal places. Yen, won, Chilean pesos and others are shown and read as whole numbers. Currencies with three decimal places (BHD, IQD, JOD, KWD, LYD, OMR, TND) are still not supported, because amounts are stored in hundredths.
- The interface speaks Spanish, French, German, Portuguese, Arabic and Simplified Chinese, besides English and Hindi. Arabic is laid out from right to left.
- Long amounts shrink to fit their card instead of running out of it.

**Accounts**
- New Accounts page: balance, minimum balance, interest rate and yearly fees for each bank account, with the interest they earn and what money held by a minimum balance could earn elsewhere.
- Choose an account when you import a statement. Its closing balance is taken over, and an older statement never replaces a newer balance.
- Transactions can be filtered by account, and so can the questions on the Insights page. Deleting an account keeps its transactions.

**Insights**
- New question: "Which payments repeat every month?" finds subscriptions and other regular payments and adds up their yearly cost.


## 1.1.0
**For everyone, not only India**
- Choose the currency (20 currencies with two decimal places), the number and date format, the language and the theme: at first start or in Settings.
- Hindi interface next to English. Translations are one JSON file each: see `docs/TRANSLATING.md`.
- Light theme, or the same theme as the computer. Text contrast is at least 4.5:1 in both themes, dialogs keep the keyboard focus, every control has a name, and there is a skip link.

**Statements**
- New bank formats: OFX, QFX, QIF, MT940 and CAMT.052/053. A file in another currency than the ledger waits for review and is never converted.
- US, UK and European layouts: rows without a year, "Paid in/Paid out", "Soll/Haben" and other column titles, pound, euro and yen signs, decimal commas, one signed amount column.
- Day/month or month/day can be chosen for each import. When every date in a file fits both, the app says which way it read them.
- CSV files with semicolons or tabs, Windows-1252 text and signed amounts.
- Scanned PDFs are read with OCR when Tesseract is installed. Every row of a scan waits for review.
- "Share a statement layout" makes a copy of a statement with personal details hidden, for bug reports. See `docs/ADDING_A_BANK.md`.

**Your data**
- Export to Excel and JSON as well as CSV. Back up everything in one click and restore a backup; the current ledger is saved first.
- Sample data uses recent dates and can be removed in one click.

**Insights**
- Three questions about a month: "Help me save more", "Which category has the most spending?" and "Compare with the previous month". The C engine calculates every number. The local model, if it is running, only explains them, and an answer with an amount that was not calculated is not shown.

**Fixes**
- Ledgers with more than 1,500 transactions: the page received only the newest 1,500, so totals for a period, budget details and the CSV export could be too low.
- Editing a transaction whose category came from an imported file no longer changes the category.
- Reports and the AI summary use the chosen currency instead of always INR.
- An import no longer waits for the AI when no AI is installed.
- Choosing a page while the app is still loading no longer jumps back to the overview.
- `START_QUILLPENNY.bat` compiles every file in `src/`.

## 1.0.0 (first public release)
- Removed the startup intro video (it belonged to the old "Ledger AI" name): `web/intro.js`, `web/intro/`, its styles and its test are gone, and the app opens straight to the overview.
- The app is now called **Quillpenny** (it was "Ledger AI"). The data file is still `data/ledger.db`; nothing about existing data changes. Version numbers restart at 1.0.0 with semantic versioning; the 7.x numbers below are the project's earlier internal numbering. Environment variables are now `QUILLPENNY_PORT` and `QUILLPENNY_CONTEXT`, the request header is `X-Quillpenny-Token`, and the server file is `quillpenny-server` (Windows: `START_QUILLPENNY.bat`).
- The server handles several requests at the same time (a pool of 8 worker threads, each with its own SQLite connection). A slow or stalled request, such as an AI call or a client that connects and sends nothing, no longer freezes the app. Connections time out after 30 seconds. New test `test_concurrency.py`; the key tests also pass under ThreadSanitizer (`make tsan`).
- The 2,700-line `src/main.c` plus six header-only modules became 17 `.c`/`.h` module pairs (`platform`, `config`, `util`, `jsonfield`, `db`, `response`, `sha512`, `gpay`, `parse`, `store`, `ai`, `ai_jobs`, `jobs`, `life`, `pdf`, `api`, `http`) and a small `main.c`. The code is formatted with clang-format and checked with clang-tidy.
- The server refuses to open a database written by a newer release (nothing is changed) and `/api/health` reports the version. New `test_migration.py` upgrades a database fixture from every earlier release; see `docs/RELEASING.md` and `docs/UPGRADING.md`.
- Continuous integration on Windows, Linux and macOS, sanitizer and lint jobs, browser tests; a release workflow builds portable packages for each system with SHA-256 and SHA-512 checksums.
- Security: the session token is now 256 random bits from the operating system (it was built from `rand()` and the clock). Every API call except `/api/health` now needs the token, GET requests included, and it must match exactly. The server also checks the `Host` header (DNS-rebinding protection) and requires an `Origin`, when sent, to be this server's own address.
- Security: the JSON field reader moved to `src/jsonfield.c` and was rewritten. It no longer mistakes text inside a value for a key, prefers top-level keys, decodes `\t`, `\b`, `\f` and `\uXXXX` (including emoji) correctly, and never overruns a buffer.
- Imported files are now fingerprinted with SHA-512 (the `doc_hash` stored with each import was SHA-256). Existing imports keep their old 64-digit hash; nothing in the app compares these hashes, so no data changes. Row identity still uses its own non-cryptographic fingerprint, unchanged, so re-imports stay idempotent.
- Fix: the server no longer exits on Linux and macOS when a browser disconnects before the answer is sent (SIGPIPE).
- New tests: `test_security.py`, `fuzz_http.py`, `test_jsonfield.c` and `fuzz_parser.c`; `make check-c` and `make sanitize`; a sanitizer job in CI.
- AI is model-agnostic in wording: all "Qwen" text removed from the interface, messages and docs.
- The AI status chip in the footer and the Insights panel now show the loaded model's name in a tidy form (for example "Mistral 7B Instruct v0.3 · Q5_K_M"), read from the model server's `/v1/models` answer.
- `/api/ai/status` returns a `model` field when the AI is ready.
- Settings → AI server: address, port, context size, optional API key and a Test connection button. Works with llama.cpp, Ollama, LM Studio and other OpenAI-compatible servers (plain HTTP). Settings are kept in `data/ai_settings.json`.
- Servers that reject the `enable_thinking` field are handled: the request is repeated without it. New "Answer length" setting multiplies the answer limit (1x, 2x, 4x).
- Linux and macOS: Start offline AI now works through the new `tools/start_ai.sh` (previously Windows only); quitting the app stops the model there too.
- Model self-test after Test connection (and a Run model self-test button): checks that the model returns valid JSON with the right date and amount, and warns when it is too weak.
- Wording when the AI is off: the footer says AI OFF and the messages say that everything else works without it.
- The local model start-up script takes its port and context size from these settings.

## 7.9.8 (public release)
- Repository prepared for public release: MIT licence, third-party notices, clean layout.
- Removed bundled binaries, logs and database files from the repository. Poppler and llama.cpp are downloaded on first use.
- Consolidated documentation; old per-version notes replaced by this file.
- Pointer in the Poppler error message now refers to `README.md`.
- No change to behaviour.

## 7.9.1 to 7.9.7
- 7.9.1 Lifecycle: the app and local model stop when the browser closes; Quit button; lower CPU priority for the model.
- 7.9.2 Verified-direction rows are saved at once so imported statements appear in the Overview.
- 7.9.3 to 7.9.4 Review table layout, interface text cleanup, Quit button below Settings.
- 7.9.5 Type and Category choices on pending rows are kept while approving other rows.
- 7.9.6 Source label correction.
- 7.9.7 Startup intro video.

## 7.9.0
- Universal statement import: durable job queue, provider-neutral parser, reconciliation, stable row ids, bulk approve, undo, import history, bounded AI help.

## 7.4 to 7.8
- 7.4 PDF text extraction with Poppler.
- 7.5 Google Pay parser.
- 7.6 Review queue with paging and bulk approve.
- 7.7 AI context limits and single AI slot.
- 7.8 FamX statements and reconciliation.

## 6.x to 7.3
- Ledger, budgets, analytics, motion and refresh behaviour, atomic CSV batches, local AI (llama.cpp) and document import.
