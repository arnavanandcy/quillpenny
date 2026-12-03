"""One version everywhere: VERSION, src/version.h, the newest CHANGELOG heading, the README and /api/health must agree,
and the number must be a valid semantic version (MAJOR.MINOR.PATCH)."""
import http.client, json, pathlib, re, subprocess, tempfile
root = pathlib.Path(__file__).resolve().parents[1]
version = (root / 'VERSION').read_text().strip()
assert re.fullmatch(r'(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*)(-[0-9A-Za-z.-]+)?', version), 'not a semantic version: ' + version
h = re.search(r'#define QP_VERSION "([^"]+)"', (root / 'src/version.h').read_text()).group(1)
assert h == version, ('src/version.h', h, version)
first = re.search(r'^## (\S+)', (root / 'CHANGELOG.md').read_text(), re.M).group(1)
assert first == version, ('newest CHANGELOG heading', first, version)
assert re.search(r'\*\*Version %s\*\*' % re.escape(version), (root / 'README.md').read_text()), 'README version line'
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
    PORT = 18798
    p = subprocess.Popen([str(root / 'quillpenny-server'), str(root), d + '/t.db', str(PORT)], stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    try:
        assert version in p.stdout.readline(), 'start-up line shows the version'
        c = http.client.HTTPConnection('127.0.0.1', PORT, timeout=5); c.request('GET', '/api/health')
        assert json.loads(c.getresponse().read())['version'] == version
    finally:
        p.terminate(); p.wait(timeout=10)
print('PASS: version %s agrees across VERSION, src/version.h, CHANGELOG, README and /api/health' % version)
