# Help Quillpenny read your bank's statement

If your statement is not read correctly, you can help without sharing any personal data.

## Before you report it

1. Look for another download format on your bank's website. OFX, QFX, QIF, MT940, CAMT.053 and CSV are read more reliably than PDF.
2. On the Import page, try the other date order.

## Make a copy without personal details

1. Open **Settings → Your data → Share a statement layout** and choose the file (PDF, TXT or CSV).
2. The app replaces every word it does not know with `x`, and every digit outside a date with a random digit. Dates, column titles and payment types stay, because they show the layout.
3. Read the text once. Change anything you do not want to share, such as a date.
4. Save it and attach it to a new bug report. Say which bank and country it is from, how many payments the statement shows, and how many the app found.

Never attach the original statement, a screenshot of it, or your `data/` folder.

Balances in the copy do not add up, because the digits are random. That is expected.

## For developers

1. Add the copy to `tests/fixtures/intl/` with invented names and with amounts that do add up.
2. Add the expected rows to `tests/test_intl_parsing.py` and run it.
3. Most layouts only need a new column title in `uni_header_word()` or a new balance label in `uni_summary()`, both in `src/parse.c`. Structured formats live in `src/formats.c`.
4. Run `make check-c` (parser fuzzing) and the import tests in `docs/TESTING.md`.

Rules that keep imports safe:

- The parser reads what the statement says. When something is unclear, the row waits for review.
- Do not write a reader for one bank when a new column title in the general parser is enough.
- Row ids must stay the same for files that already import, or people get duplicates.
