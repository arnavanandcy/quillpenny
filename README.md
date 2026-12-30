# Quillpenny

A personal finance tracker that runs entirely on your own computer. Add income and expenses, import bank and wallet statements (PDF, CSV, OFX, QIF, MT940, CAMT), see totals, charts and budgets, and optionally use a local AI model for category suggestions and short summaries.

**Version 1.2.0** · MIT licence · C11 server, SQLite, plain HTML/CSS/JavaScript

![Overview](docs/images/overview.png)

| Ask about a month (light theme) | Hindi |
|---|---|
| ![Suggested questions](docs/images/questions-light.png) | ![Hindi interface](docs/images/overview-hindi.png) |

| Accounts | Arabic, right to left |
|---|---|
| ![Accounts](docs/images/accounts.png) | ![Arabic interface](docs/images/overview-arabic.png) |

## Features

- **Ledger:** add, edit, delete and search transactions; types are income, expense, transfer, refund and adjustment. Totals count income, expense and refund only: net = income − expense + refund.
- **Exact money:** amounts are stored as whole minor units (paise), never as floating point.
- **Statement import:** PDF, text and CSV statements from many banks, and the bank formats OFX, QFX, QIF, MT940 and CAMT.053. Indian, US, UK and European layouts are supported, with dedicated readers for Google Pay and FamX. Scanned PDFs work when Tesseract is installed.
- **Checked before saving:** parsed totals and balances are compared with the statement. Rows with a verified direction are saved; doubtful rows wait in a review queue. Re-importing the same file adds nothing twice, and a whole import can be undone.
- **Background jobs:** imports run in a worker, show their progress and survive leaving the page or restarting the app.
- **Budgets, categories and rules:** monthly category budgets, custom keyword rules and reports.
- **Accounts:** balances from your statements, minimum balances, interest and fees, and what idle money costs you.
- **Questions about a month:** where you could save, which category is largest, what changed since the month before, and which payments repeat every month. The numbers are calculated by the C engine; the AI is not needed.
- **Your data stays yours:** export to CSV, Excel or JSON, back up everything in one click, and restore it on another computer.
- **Your language and currency:** English, Hindi, Spanish, French, German, Portuguese, Arabic and Chinese; 147 currencies; local number and date formats; dark and light themes; full keyboard use.
- **Optional local AI:** any GGUF model served by llama.cpp suggests categories, reads unfamiliar layouts and writes a short summary. The model never decides amounts, dates or income versus expense; every AI result is checked by the C code, and AI-read rows always wait for your approval.
- **Closes cleanly:** the app and the model stop when you close the browser tab, or with the Quit button.
- **Private by construction:** the server listens on `127.0.0.1` only, requires a per-launch session token for changes, and uses prepared SQL statements and escaped output.

## Quick start

### Windows 10/11

1. Install [MinGW-w64 GCC](https://www.mingw-w64.org/) and make sure `gcc` works in a terminal.
2. Download the release ZIP (or clone this repository) and extract it.
3. Double-click `START_QUILLPENNY.bat`. It compiles the server, downloads Poppler for PDF import in the background if needed, starts the app and opens your browser.

### Linux

```sh
sudo apt install gcc make libsqlite3-dev poppler-utils   # or your distribution's equivalent
./START_LINUX.sh
```

Then open the address printed in the terminal (it contains the session token). The AI is optional; see below. On Linux and macOS the app starts the model through `tools/start_ai.sh`, which needs `llama-server` (macOS: `brew install llama.cpp`) in `runtime/` or on your PATH.

### Optional: scanned statements (OCR)

Install Tesseract and restart the app: `sudo apt install tesseract-ocr` on Linux, `brew install tesseract` on macOS. On Windows, copy a Tesseract installation (with `tesseract.exe` and its `tessdata` folder) to `runtime/tesseract/`.

### Optional AI

Put one `.gguf` model file in `models/`. Start it from **Insights → Start offline AI**, or tick the AI option when importing. On Windows the llama.cpp runtime is downloaded into `runtime/` the first time; on Linux and macOS install `llama-server` yourself (see above). Details: [docs/AI.md](docs/AI.md).

You can also use any OpenAI-compatible server (llama.cpp, Ollama, LM Studio and similar): open **Settings → AI server**, enter its address and port (and an API key if it needs one), then press **Test connection**. The model's name is shown in the footer, and the connection test also runs a short **model self-test** that warns you if the model is too weak to return valid JSON.

### What leaves your computer

Nothing, by default. The AI server is the local model on `127.0.0.1`. If you change **Settings → AI server** to another machine, the text the AI works on (statement excerpts, transaction descriptions, and the totals and answers it explains) is sent to that server over plain HTTP, and the saved API key is stored unencrypted in `data/ai_settings.json`. Only do this on a network you trust.

## Documentation

| Topic | File |
|---|---|
| How it is built | [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) |
| Statement import | [docs/V7_9_UNIVERSAL_IMPORT.md](docs/V7_9_UNIVERSAL_IMPORT.md) |
| AI features and safeguards | [docs/AI.md](docs/AI.md) |
| Tests | [docs/TESTING.md](docs/TESTING.md) |
| Help with your bank's statement | [docs/ADDING_A_BANK.md](docs/ADDING_A_BANK.md) |
| Add a language | [docs/TRANSLATING.md](docs/TRANSLATING.md) |
| Third-party software | [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) |
| History | [CHANGELOG.md](CHANGELOG.md) |

## Known limits

- Scanned PDFs need Tesseract, and OCR can misread digits, so every row of a scan waits for review.
- When every date in a file fits both day/month and month/day, the app picks one and says so. You can choose the order for each import.
- One currency for the whole ledger. Amounts are not converted, and the seven currencies with three decimal places (such as KWD) are not supported.
- Statements that print the date only on the first payment of a day are not read reliably; use a CSV or OFX export instead.
- Backups are not encrypted.
- The translations have not been reviewed by native speakers yet; corrections are welcome (see [docs/TRANSLATING.md](docs/TRANSLATING.md)).
- Transfers between your own accounts are recorded by direction (income or expense) until you edit their type.
- The automated tests run on Windows, Linux and macOS, but with a stand-in for the AI model. Real models are checked by hand.
- Overlapping statements without reference numbers can import the same row twice.

## Tests

```sh
make
python3 tests/test_v79_jobs.py
```

See [docs/TESTING.md](docs/TESTING.md) for the whole list.

## Contributing

Issues and pull requests are welcome. See [CONTRIBUTING.md](CONTRIBUTING.md). Report security problems as described in [SECURITY.md](SECURITY.md).

## Licence

[MIT](LICENSE). Third-party components and downloaded tools have their own licences: see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
