"""Static guard: every SQLite API used by src/ must be wrapped in vendor/winsqlite3_bridge.c,
otherwise the Windows build (which links the bridge instead of libsqlite3) fails to link.
This cannot prove the Windows build works; it prevents one known failure class."""
import pathlib, re, sys
root = pathlib.Path(__file__).resolve().parents[1]
used = set()
for f in (root / 'src').glob('*'):
    used |= set(re.findall(r'\bsqlite3_[a-z0-9_]+', f.read_text()))
bridge = set(re.findall(r'\bsqlite3_[a-z0-9_]+', (root / 'vendor' / 'winsqlite3_bridge.c').read_text()))
# names that are only types/macros, not functions
ignore = {'sqlite3_stmt', 'sqlite3_int64'}
missing = sorted(n for n in used - bridge - ignore)
if missing:
    print('FAIL: not wrapped for Windows:', ', '.join(missing)); sys.exit(1)
print('PASS: all', len(used - ignore), 'SQLite APIs used by src/ are wrapped by the Windows bridge')
