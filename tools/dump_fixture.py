#!/usr/bin/env python3
"""Turn a database into a migration-test fixture: tests/migration/<name>.sql.
Run this against a database created by the release you are about to publish (with SYNTHETIC data only),
see docs/RELEASING.md. Usage: python3 tools/dump_fixture.py data/ledger.db v1_0_0"""
import pathlib, sqlite3, sys
db, name = sys.argv[1], sys.argv[2]
con = sqlite3.connect(db)
version = con.execute('PRAGMA user_version').fetchone()[0]
out = pathlib.Path(__file__).resolve().parents[1] / 'tests' / 'migration' / (name + '.sql')
lines = ['-- Migration fixture "%s": a database as written by that release (synthetic data only).' % name]
lines += [l for l in con.iterdump() if not l.startswith('BEGIN') and not l.startswith('COMMIT')]
lines.append('PRAGMA user_version=%d;' % version)
out.write_text('\n'.join(lines) + '\n', encoding='utf-8')
print('wrote', out, 'schema version', version)
