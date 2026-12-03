This folder holds programs that Quillpenny downloads or that you place here yourself.
Nothing in it is part of the repository.

- runtime/poppler/  : Poppler (pdftotext.exe) for PDF import on Windows.
                      Downloaded automatically by START_QUILLPENNY.bat.
- runtime/          : llama.cpp (llama-server.exe and its DLLs) for the optional AI.
                      Downloaded the first time AI is started, or copy them here.

On Linux and macOS, install poppler-utils with your package manager instead, and put llama-server (llama.cpp) here or on your PATH; tools/start_ai.sh uses it.
