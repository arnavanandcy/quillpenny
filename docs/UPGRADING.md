# Upgrading and verifying downloads

## Verify a download

Each release lists `SHA256SUMS` and `SHA512SUMS`. Check the package you downloaded:

```sh
sha256sum -c SHA256SUMS --ignore-missing        # Linux
shasum -a 256 -c SHA256SUMS --ignore-missing    # macOS
```

On Windows PowerShell: `Get-FileHash .\quillpenny-1.2.0-windows-x86_64.zip -Algorithm SHA256` and compare the value with the file. Releases also carry a build-provenance attestation you can check with `gh attestation verify <file> --repo <owner>/<repo>`.

## Upgrade

1. Quit Quillpenny (the Quit button).
2. Copy your `data/` folder somewhere safe. The app also makes its own backup in `data/backup/` before changing an old database, but your own copy costs nothing.
3. Unzip the new release into a **new** folder, then copy your old `data/` folder into it (and `models/` and `runtime/` if you use a local AI model).
4. Start it. Your data is upgraded in place.

Never run an older release on a database that a newer one has upgraded: the older program refuses to open it, on purpose, and leaves the file untouched. To go back, restore the copy from step 2.

## Notes per release

### 1.2.0
- Nothing to do. Your ledger gets an empty list of accounts; existing transactions belong to no account until you choose one.

### 1.1.0
- Nothing to do: your ledger opens as it is, in rupees, in English and with the dark theme. Change these in Settings.
- From this version you can move to another computer with **Settings → Back up now** and **Restore a backup**.

### 1.0.0
- The app was renamed from "Ledger AI" to Quillpenny. Your data file keeps its name (`data/ledger.db`) and needs no change.
- Environment variables are now `QUILLPENNY_PORT` and `QUILLPENNY_CONTEXT`; the launcher is `START_QUILLPENNY.bat` (Windows), `START_LINUX.sh` or `START_MAC.command`.
- Version numbers restart at 1.0.0.
