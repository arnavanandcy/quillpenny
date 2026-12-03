# Quillpenny V7.9 — Universal Statement Import

## What changed
- `src/parse.c`: provider-neutral parser (dates, amounts, header columns, multi-line rows, running-balance chain, header-summary reconciliation, direction inference, deterministic category rules, stable idempotent external ids).
- `src/store.c`: schema migration (PRAGMA user_version=2, VACUUM INTO backup first), atomic idempotent commit, review queue, bulk approve/reject, import history + undo.
- `src/jobs.c`: durable single-worker job pipeline (queued → extracting → parsing → validating → committing → interpreting → completed/failed/cancelled/discarded), restart recovery, cancel, retry, discard.
- `web/import_jobs.js`: persistent job card, polling that survives navigation/reload, Overview banner, review queue, import history.
- Google Pay (V7.5) and FamX (V7.8) parsers are kept as preferred adapters; their external ids are unchanged so dedupe still works.
- Hard-coded personal name removed (profile nickname used if >= 4 chars).
- Windows bridge: added missing sqlite wrappers (bind_int, bind_null, errmsg).
- `tools/start_ai.ps1`: detects CPU-only vs CUDA runtime.

## AI policy
Verified rows are committed BEFORE any AI call. The model only suggests categories for held "Other" rows (batches of 12, max 300 rows, 150 s timeout, stop after 2 failures); it never changes type, amount or date. AI-assisted extraction runs only when no parser recognises the layout; every returned date/amount must appear in the source chunk, and rows go to review only. Unspecified is never Other; incoming money is never assumed to be income.

## Tests changed in this release
- `test_v77_context.py`: AI bounds now live in C (`jobs.c`), assertions updated.
- `test_browser_consistency.py`, `test_v62_browser.py`: were stale (count-up animation timing, missing `type=submit`, hidden-modal wait, modal covering refresh button). Fixed; app behaviour unchanged.
