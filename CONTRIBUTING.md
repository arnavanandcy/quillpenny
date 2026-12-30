# Contributing

Thank you for helping. Small, focused pull requests are easiest to review.

## Build and test

```sh
sudo apt install gcc make libsqlite3-dev poppler-utils
make
python3 tests/smoke_test.py
python3 tests/test_v79_jobs.py
```

The full list of tests is in `docs/TESTING.md`. Browser tests need Playwright and Chromium.

## Guidelines

- Keep money as integer minor units. Do not use floating point for amounts.
- Escape every dynamic value in the interface with `esc()`.
- Use prepared SQL statements, never string-built SQL.
- Add or update a test with every bug fix or feature. Use synthetic data only; never commit real statements or personal data.
- C code: C11, builds warning-free with `-Wall -Wextra`; check buffer sizes on every copy.
- Write interface text in plain English in the code and add its translation to the files in `web/lang/` ([docs/TRANSLATING.md](docs/TRANSLATING.md)).
- Use the colour tokens in `web/style.css`, so both themes keep working.
- The AI must never decide amounts, dates or income versus expense.

## Adding support for a new statement layout

See [docs/ADDING_A_BANK.md](docs/ADDING_A_BANK.md). The app can make a copy of a statement with personal details hidden; please never attach a real one.

## Pull requests

Describe what changed and how you tested it. Run the tests you touched before opening the request.
