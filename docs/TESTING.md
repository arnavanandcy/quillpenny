# Testing

Tests live in `tests/`. Python tests start the real server on their own port with a temporary database and call the API. Use synthetic data only.

## Run the main tests (Linux)

```sh
sudo apt install gcc make libsqlite3-dev poppler-utils
make
for t in tests/smoke_test.py tests/test_edit_and_batch.py tests/test_manual_csv_consistency.py \
         tests/test_v62_budget_refresh.py tests/test_v74_pdf_endpoint.py tests/test_v75_pdf_import.py \
         tests/test_v76_bulk.py tests/test_v77_context.py tests/test_v78_famx.py \
         tests/test_v79_jobs.py tests/test_v79_scale.py tests/test_concurrency.py tests/test_v7_ai_mock.py \
         tests/test_v791_lifecycle.py tests/test_ai_settings.py tests/test_ai_compat.py tests/test_ai_launcher.py tests/test_security.py tests/test_prefs.py tests/test_intl_parsing.py tests/test_formats.py tests/test_portability.py tests/test_ask.py tests/test_accounts.py tests/test_redact.py tests/test_ocr.py tests/test_sha512.py tests/test_migration.py tests/test_version.py tests/check_windows_bridge.py; do python3 $t || echo "FAILED: $t"; done
node tests/test_frontend_projections.js && node tests/test_money.js
```

## Security and sanitizer checks

```sh
make check-c                      # JSON reader unit + fuzz test and parser fuzz, with AddressSanitizer and UBSan
make sanitize                     # rebuilds quillpenny-server with the same sanitizers
ASAN_OPTIONS=detect_leaks=0 python3 tests/fuzz_http.py    # malformed and hostile HTTP requests
ASAN_OPTIONS=detect_leaks=0 python3 tests/test_security.py
make                              # restore the normal build
```

`test_sha512.py` compares the SHA-512 code with Python's `hashlib` (block boundaries, chunked input, one megabyte). `test_security.py` checks the random token, the token on GET requests, Host and Origin checks and the JSON field reader through the API. `fuzz_http.py` expects the server to survive and, on the sanitizer build, to report nothing.

Some tests need Python packages used by their data generators; see the imports at the top of each file.

## Concurrency, upgrades and versions

- `make tsan` builds the server with ThreadSanitizer; run `test_concurrency.py`, `test_v79_jobs.py`, `test_v7_ai_mock.py`, `test_ai_settings.py` and `test_v791_lifecycle.py` against it. Any data-race report fails the run.
- `test_concurrency.py` checks that a stalled client does not block others and that parallel reads and writes stay correct.
- `test_migration.py` opens every database fixture in `tests/migration/` (one per release), checks that nothing is lost and that a backup is made, and checks that a database from a newer release is refused untouched.
- `test_version.py` checks that `VERSION`, `src/version.h`, the top of `CHANGELOG.md` and `/api/health` agree.
- Style: `clang-format --dry-run --Werror src/*.c src/*.h` and `clang-tidy src/*.c -- -std=c11 -Ivendor` (the CI lint job).

## What the 1.1 tests cover

- `test_intl_parsing.py`, `test_formats.py`: US, UK and European layouts and the bank formats, with synthetic files in `tests/fixtures/intl/`. `make check-c` also feeds damaged copies of them to the readers.
- `test_portability.py`: exports, backup, restore, refused backups, and a ledger of 2,000 rows.
- `test_ask.py`: the numbers behind the suggested questions, and what the model receives.
- `test_accounts.py`: accounts, balances from statements, whole-number currencies and repeating payments.
- `test_redact.py`: nothing personal survives, and the result still parses.
- `test_ocr.py`: a scanned page, when Tesseract is installed.
- `test_ui_browser.py`: setup, themes, contrast, keyboard, names of controls, export and restore in a real browser.
- `test_i18n_browser.py`: every text the interface shows is translated in every language; Arabic is also checked for its right-to-left layout. Add codes to check only some (`es fr`). `--list` prints what is missing.

New tests use `tests/qp_server.py`, which starts a server with its own folder and port.

## Browser tests

`test_ai_selftest_browser.py`, `test_browser_consistency.py`, `test_v62_browser.py`, `test_v79_browser.py` and `test_v795_review_drafts.py` use Playwright with Chromium. Install with `pip install playwright` and `playwright install chromium`. Some of them point at a Chromium path such as `/usr/bin/chromium`; adjust it for your system.

## Test data

All samples and fixtures are synthetic: fictional banks ("Sample Bank Ltd", "Fictional Student Bank"), masked account numbers, invented people ("Example Person", "Test Friend") and invented amounts. Merchant names such as Swiggy or Uber are real brands used only as text. Never add a real statement to the repository.

## The mock model

AI tests start a small fake llama server on port 8766 that answers `/health` and `/v1/chat/completions`, including deliberately bad answers. They test the integration, not model quality.

## What is not covered by automation

The Windows build and launcher, a real model on a GPU, scanned PDFs and real private statements.
