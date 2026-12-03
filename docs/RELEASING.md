# Releasing

Quillpenny uses [semantic versioning](https://semver.org): `MAJOR.MINOR.PATCH`.

- **PATCH** (1.0.1): bug fixes only. No schema change.
- **MINOR** (1.1.0): new features. A schema change is allowed if it only adds things, and the migration is tested.
- **MAJOR** (2.0.0): anything that can break existing data, files or the API contract. Needs upgrade notes.

The database schema has its own number (`UNI_SCHEMA_VERSION` in `src/store.h`, stored as `PRAGMA user_version`). The server backs up an older database into `data/backup/` before upgrading it, and refuses to open a database from a newer release without touching it.

## Checklist

1. Update the version in **three** places: `VERSION`, `QP_VERSION` in `src/version.h`, and a new heading at the top of `CHANGELOG.md`. `tests/test_version.py` fails if they disagree.
2. If the schema changed, bump `UNI_SCHEMA_VERSION` and write the migration in `src/store.c`.
3. Create a migration fixture from the release you are about to publish, with synthetic data only:
   `python3 tools/dump_fixture.py data/ledger.db v1_1_0` (writes `tests/migration/v1_1_0.sql`). `tests/test_migration.py` then proves that this release opens every older fixture and keeps its data.
4. Add upgrade notes to `docs/UPGRADING.md` when anything is different for the user.
5. Make sure CI is green on Windows, Linux and macOS (all jobs, including sanitizers, ThreadSanitizer and lint).
6. Tag and push: `git tag v1.1.0 && git push origin v1.1.0`. The tag must equal `VERSION`; the release workflow refuses a mismatch.
7. The workflow builds portable packages for Windows, Linux and macOS, writes `SHA256SUMS` and `SHA512SUMS`, adds a build-provenance attestation, and creates a **draft** GitHub release. Read it, then publish.

## Packages

`tools/package.sh <label> <binary> [dir]` builds one package: the program, `web/`, `samples/`, `docs/`, the start script for that system, the licence files and `PACKAGE_INFO.txt`. Data (`data/`), models and the llama.cpp runtime are never included. Packages are portable: unzip and run.

## Not covered by automation

Code signing (Windows Authenticode, macOS notarisation) is not set up, so Windows SmartScreen and macOS Gatekeeper warn on first start. Say so in the release notes until signing is added.
