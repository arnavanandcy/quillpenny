# Security

Quillpenny listens only on `127.0.0.1`. Every API call except `/api/health` needs a per-launch session token (256 random bits from the operating system's random source) in the `X-Quillpenny-Token` header, compared in constant time. Requests must carry a `Host` of `127.0.0.1:<port>` or `localhost:<port>` (protection against DNS rebinding) and, when they send an `Origin`, the same address. SQL uses prepared statements and output is escaped. It is a local tool and is not designed to be exposed to a network.

## Reporting a vulnerability

Please do not open a public issue. Use GitHub's **Report a vulnerability** option on the repository's Security tab. Include the version, steps to reproduce and the impact. Do not include real financial data.

## Known limitations

- The server reads fields from JSON with a small hand-written reader (`src/jsonfield.c`), not a full JSON parser. It is string-aware, decodes all escapes and is unit- and fuzz-tested under AddressSanitizer, but it does not validate the whole document.
- The server handles up to eight requests at the same time, and a connection that sends nothing is closed after 30 seconds. A program on the same computer that opens many connections can still slow the app down; nothing outside the computer can reach it.
- Traffic is plain HTTP on the loopback interface. An API key for a remote AI server is stored unencrypted in `data/ai_settings.json`, and data sent to a remote AI server is not encrypted in transit.
- The database is not encrypted. Quillpenny does not implement its own encryption. Turn on full-disk encryption (BitLocker on Windows, FileVault on macOS, LUKS on Linux) to protect `data/ledger.db` and the files next to it. Encrypting the database itself would need a SQLCipher build, which is a possible future change.
