"""Upgrade safety: every database fixture in tests/migration/ (one per release, synthetic data) must open with the
current server, keep all of its data, be upgraded to the current schema, be backed up first, and keep working.
A database written by a NEWER release must be refused untouched. See docs/RELEASING.md."""
import http.client, json, pathlib, re, sqlite3, subprocess, tempfile, time
root = pathlib.Path(__file__).resolve().parents[1]
PORT = 18797
SCHEMA = int(re.search(r'#define UNI_SCHEMA_VERSION (\d+)', (root / 'src/store.h').read_text()).group(1))
SAMPLE = open(root / 'tests/test_v78_famx.py', encoding='utf-8').read().split("SAMPLE='''")[1].split("'''")[0]

def start(db):
    p = subprocess.Popen([str(root / 'quillpenny-server'), str(root), str(db), str(PORT)], stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    line = p.stdout.readline(); m = re.search(r'token=([0-9a-f]+)', line)
    return p, (m.group(1) if m else None), line

def call(tok, path, body=None):
    c = http.client.HTTPConnection('127.0.0.1', PORT, timeout=20)
    c.request('POST' if body is not None else 'GET', path, body=json.dumps(body) if body is not None else None,
              headers={'X-Quillpenny-Token': tok, 'Content-Type': 'application/json'})
    r = c.getresponse(); data = json.loads(r.read()); c.close(); return data

def snapshot(db):
    con = sqlite3.connect(db)
    tx = con.execute('SELECT id,date,description,type,amount_minor,category FROM transactions ORDER BY id').fetchall()
    con.close(); return tx

fixtures = sorted((root / 'tests/migration').glob('*.sql'))
assert fixtures, 'no migration fixtures'
for fx in fixtures:
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
        db = pathlib.Path(d) / 'ledger.db'
        con = sqlite3.connect(db); con.executescript(fx.read_text()); con.commit()
        old_version = con.execute('PRAGMA user_version').fetchone()[0]; con.close()
        assert old_version <= SCHEMA, (fx.name, old_version)
        before = snapshot(db); assert before, fx.name
        p, tok, _ = start(db)
        try:
            assert tok, fx.name + ': server did not start'
            api = call(tok, '/api/transactions')['transactions']
            assert len(api) == len(before) and sorted(t['amount_minor'] for t in api) == sorted(r[4] for r in before), fx.name
            assert call(tok, '/api/analytics') is not None
            # the migrated database accepts new work
            assert call(tok, '/api/transactions', {'date': '2026-11-01', 'description': 'after upgrade', 'type': 'expense', 'category': 'Food', 'amount': '1.00'})['ok'], fx.name
            imp = call(tok, '/api/import/import', {'provider': 'famx', 'text': SAMPLE}); assert imp['ok'], (fx.name, imp)
            if fx.stem == 'v7_9_8':   # the statement was imported by that release: row identity must be stable across versions
                assert imp['duplicates'] == 3 and imp['imported'] == 0, (fx.name, imp)
        finally:
            p.terminate(); p.wait(timeout=10)
        con = sqlite3.connect(db)
        assert con.execute('PRAGMA user_version').fetchone()[0] == SCHEMA, fx.name
        cols = {r[1] for r in con.execute('PRAGMA table_info(import_batches)')}
        assert {'provider', 'doc_hash', 'filename', 'job_id'} <= cols, (fx.name, cols)
        assert con.execute("SELECT count(*) FROM sqlite_master WHERE name='import_jobs'").fetchone()[0] == 1
        con.close()
        after = snapshot(db)
        assert after[:len(before)] == before, fx.name + ': existing transactions changed'
        if old_version < SCHEMA:
            backups = list((pathlib.Path(d) / 'backup').glob('*.db')); assert len(backups) == 1, (fx.name, backups)
            assert snapshot(backups[0]) == before, fx.name + ': backup differs from the original'
        # second start: nothing is migrated or backed up again
        p, tok, _ = start(db)
        try:
            assert len(call(tok, '/api/transactions')['transactions']) == len(after)
        finally:
            p.terminate(); p.wait(timeout=10)
        if old_version < SCHEMA: assert len(list((pathlib.Path(d) / 'backup').glob('*.db'))) == 1, fx.name + ': backed up twice'
    print('  ok:', fx.name, '(schema %d -> %d)' % (old_version, SCHEMA))

# a database from a newer release is refused and left exactly as it was
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
    db = pathlib.Path(d) / 'ledger.db'
    con = sqlite3.connect(db); con.executescript('CREATE TABLE transactions(id INTEGER PRIMARY KEY, note TEXT); INSERT INTO transactions(note) VALUES("future");'); con.execute('PRAGMA user_version=%d' % (SCHEMA + 50)); con.commit()
    tables = sorted(r[0] for r in con.execute("SELECT name FROM sqlite_master")); con.close()
    p = subprocess.Popen([str(root / 'quillpenny-server'), str(root), str(db), str(PORT)], stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    try: out, err = p.communicate(timeout=10)
    except subprocess.TimeoutExpired: p.kill(); raise AssertionError('server kept running on a newer database')
    assert p.returncode != 0 and 'newer version' in err, (p.returncode, err)
    con = sqlite3.connect(db)
    assert con.execute('PRAGMA user_version').fetchone()[0] == SCHEMA + 50
    assert sorted(r[0] for r in con.execute("SELECT name FROM sqlite_master")) == tables
    assert con.execute('SELECT note FROM transactions').fetchone()[0] == 'future'
print('PASS: migration (%d fixture(s), backup before upgrade, idempotent restart, newer database refused)' % len(fixtures))
