"""Concurrency: the server handles several requests at the same time.
 1. A request that blocks (the AI server never answers) must not stop other requests.
 2. Idle connections (a client that connects and sends nothing) must not stop other requests.
 3. Many writers and readers at once: no lost writes, no errors, totals add up."""
import http.client, json, pathlib, re, socket, subprocess, tempfile, threading, time
root = pathlib.Path(__file__).resolve().parents[1]
PORT = 18795
MOCK = 18796

def start(d):
    p = subprocess.Popen([str(root / 'quillpenny-server'), str(root), str(pathlib.Path(d) / 't.db'), str(PORT)],
                         stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    line = p.stdout.readline(); m = re.search(r'token=([0-9a-f]+)', line); assert m, line
    return p, m.group(1)

def call(tok, path, method='GET', body=None, timeout=30):
    c = http.client.HTTPConnection('127.0.0.1', PORT, timeout=timeout)
    c.request(method, path, body=json.dumps(body) if body is not None else None,
              headers={'Content-Type': 'application/json', 'X-Quillpenny-Token': tok})
    r = c.getresponse(); data = r.read(); c.close()
    assert r.status == 200, (path, r.status, data[:200])
    return json.loads(data)

# A "black hole" AI server: accepts connections and never answers.
hole = socket.socket(); hole.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
hole.bind(('127.0.0.1', MOCK)); hole.listen(32)
held = []
def accept_loop():
    while True:
        try: held.append(hole.accept()[0])
        except OSError: return
threading.Thread(target=accept_loop, daemon=True).start()

with tempfile.TemporaryDirectory() as d:
    p, tok = start(d)
    try:
        assert call(tok, '/api/ai/settings', 'POST', {'host': '127.0.0.1', 'port': str(MOCK), 'context': '4096'})['ok']

        # 1. three blocked AI probes (each waits for the 2.5 s health timeout) and, meanwhile, fast requests
        slow_done = []
        def slow():
            call(tok, '/api/ai/test', 'POST', {}); slow_done.append(time.time())
        ts = [threading.Thread(target=slow) for _ in range(3)]
        t0 = time.time()
        for t in ts: t.start()
        time.sleep(0.4)
        fast_start = time.time()
        for _ in range(20):
            call(tok, '/api/health')
            call(tok, '/api/transactions')
        fast_elapsed = time.time() - fast_start
        assert fast_elapsed < 2.0, 'fast requests were held up by blocked ones: %.2fs' % fast_elapsed
        assert not slow_done, 'the blocked probes finished too early to prove anything'
        for t in ts: t.join()
        assert time.time() - t0 < 6.5, 'the three blocked probes did not run side by side'

        # 2. idle connections occupy threads but do not block the rest
        idle = []
        for _ in range(5):
            s = socket.create_connection(('127.0.0.1', PORT)); idle.append(s)
        s0 = time.time()
        for _ in range(10): call(tok, '/api/transactions', timeout=5)
        assert time.time() - s0 < 2.0, 'idle connections blocked other requests'
        for s in idle: s.close()

        # 3. concurrent writers and readers
        errors = []
        W, N = 8, 25
        def writer(w):
            try:
                for i in range(N):
                    r = call(tok, '/api/transactions', 'POST', {'date': '2026-10-%02d' % (1 + i % 28), 'description': 'w%d-%d' % (w, i),
                                                                'type': 'expense', 'category': 'Food', 'amount': '10.00'})
                    assert r['ok'], r
            except Exception as e: errors.append(repr(e))
        def reader():
            try:
                for _ in range(30):
                    call(tok, '/api/transactions'); call(tok, '/api/analytics')
            except Exception as e: errors.append(repr(e))
        th = [threading.Thread(target=writer, args=(w,)) for w in range(W)] + [threading.Thread(target=reader) for _ in range(4)]
        for t in th: t.start()
        for t in th: t.join()
        assert not errors, errors[:3]
        tx = call(tok, '/api/transactions')['transactions']
        assert len(tx) == W * N, (len(tx), W * N)
        assert sum(t['amount_minor'] for t in tx) == W * N * 1000
        assert len({t['description'] for t in tx}) == W * N
        print('PASS: concurrency (blocked requests, idle connections, %d parallel writes, readers)' % (W * N))
    finally:
        p.terminate(); p.wait(timeout=10); hole.close()
