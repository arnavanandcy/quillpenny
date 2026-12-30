# Third-party software

Quillpenny is released under the MIT licence (see `LICENSE`). It uses or can download the following software, which has its own licence.

| Component | How it is used | Licence | Included in this repository? |
|---|---|---|---|
| SQLite | Database engine. `vendor/sqlite3.h` is the SQLite header. On Linux the system library is linked; on Windows the system `winsqlite3.dll` is used through `vendor/winsqlite3_bridge.c`. | Public domain | Header only |
| Tesseract OCR | Optional: reads scanned PDFs. Installed by the user and run as a separate program. | Apache-2.0 | No |
| Poppler (`pdftotext`, `pdftoppm`) | Converts PDF to text. Run as a separate program. On Windows it is downloaded on first use from the poppler-windows project; on Linux install `poppler-utils`. | GPL | No |
| llama.cpp (`llama-server`) | Optional local AI server. Run as a separate program; downloaded on first AI start or supplied by the user. | MIT | No |
| AI model files (GGUF) | Supplied by the user. | Each model has its own licence; check the model card before use or redistribution | No |
| Playwright for Python | Development only; browser tests. | Apache-2.0 | No |

Because Poppler and llama.cpp are downloaded and run as separate programs, their licences apply to those programs and their own downloads. When you redistribute a copy of Quillpenny that includes them, include their licence texts and meet their terms.

## DejaVu Sans Mono (test files only)

`tests/fonts/DejaVuSansMono.ttf` is used by the tests to draw sample statement PDFs that contain the rupee sign. It is not part of the program or of release packages. Licence: Bitstream Vera / DejaVu free licence, see `tests/fonts/LICENSE-DejaVu.txt`.
