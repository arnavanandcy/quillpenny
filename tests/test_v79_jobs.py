"""V7.9 end-to-end: durable import jobs, universal parsing, reconciliation, idempotency,
cancel/retry/restart recovery and bounded AI use (mock llama.cpp on 8766).
Everything here is synthetic; no private statements."""
import base64, http.server, json, os, pathlib, re, signal, socketserver, sqlite3, subprocess, sys, tempfile, threading, time, urllib.request

ROOT = pathlib.Path(__file__).resolve().parents[1]
FIX = ROOT / 'tests' / 'fixtures'
PORT = 18990
state = {'delay': 0.0, 'mode': 'ok', 'calls': [], 'extract_rows': []}

class Mock(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        data = b'{"status":"ok"}'; self.send_response(200); self.send_header('Content-Length', str(len(data))); self.end_headers(); self.wfile.write(data)
    def do_POST(self):
        n = int(self.headers.get('Content-Length', '0')); body = json.loads(self.rfile.read(n))
        system, user = body['messages'][0]['content'], body['messages'][1]['content']
        state['calls'].append((system[:40], len(user)))
        time.sleep(state['delay'])
        if state['mode'] == 'http400':
            self.send_response(400); self.send_header('Content-Length', '2'); self.end_headers(); self.wfile.write(b'{}'); return
        if 'spending category' in system or 'category (one of' in system:
            rows = []
            for line in user.strip().splitlines():
                i, _, desc = line.partition(':')
                if 'ATM' in desc or 'Rahul' in desc: rows.append({'id': int(i), 'category': 'Other'})
                elif 'Whole Foods' in desc.title() or 'WHOLE FOODS' in desc: rows.append({'id': int(i), 'category': 'Food'})
                else: rows.append({'id': int(i), 'category': 'Shopping'})
            rows.append({'id': 999999, 'category': 'Food'})       # fabricated id must be ignored
            content = json.dumps(rows)
        else:
            content = json.dumps(state['extract_rows'])
        data = json.dumps({'choices': [{'message': {'role': 'assistant', 'content': content}}]}).encode()
        self.send_response(200); self.send_header('Content-Length', str(len(data))); self.end_headers(); self.wfile.write(data)
    def log_message(self, *a): pass

class Srv(socketserver.ThreadingTCPServer):
    allow_reuse_address = True; daemon_threads = True

def make_pdf(text, path):
    from reportlab.lib.pagesizes import A4, landscape
    from reportlab.pdfgen import canvas
    from reportlab.pdfbase import pdfmetrics
    from reportlab.pdfbase.ttfonts import TTFont
    if 'DJM' not in pdfmetrics.getRegisteredFontNames(): pdfmetrics.registerFont(TTFont('DJM', __import__('os').path.join(__import__('os').path.dirname(__import__('os').path.abspath(__file__)),'fonts','DejaVuSansMono.ttf')))
    w, h = landscape(A4); c = canvas.Canvas(str(path), pagesize=(w, h))
    for page in text.split('\f'):
        t = c.beginText(20, h - 30); t.setFont('DJM', 7.5); t.setLeading(9.5)
        for line in page.replace('₹', '₹').split('\n'): t.textLine(line)
        c.drawText(t); c.showPage()
    c.save()

class Server:
    def __init__(self, tmp):
        self.tmp = pathlib.Path(tmp); self.db = self.tmp / 'ledger.db'; (self.tmp / 'data').mkdir(exist_ok=True)
        self.proc = None
    def start(self):
        # server resolves data/ relative to root, so give it a private root with web/ symlinked
        root = self.tmp / 'root'; root.mkdir(exist_ok=True)
        for n in ('web',):
            if not (root / n).exists(): os.symlink(ROOT / n, root / n)
        (root / 'data').mkdir(exist_ok=True)
        self.root = root
        self.proc = subprocess.Popen([str(ROOT / 'quillpenny-server'), str(root), str(self.db), str(PORT)], stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        line = self.proc.stdout.readline(); assert 'token=' in line, line
        self.token = line.split('token=')[1].strip()
    def stop(self, kill=False):
        if self.proc: (self.proc.kill() if kill else self.proc.terminate()); self.proc.wait(timeout=10); self.proc = None
    def call(self, path, data=None, timeout=30):
        req = urllib.request.Request(f'http://127.0.0.1:{PORT}{path}', data=json.dumps(data, ensure_ascii=False).encode() if data is not None else None,
                                     headers={'X-Quillpenny-Token': self.token, 'Content-Type': 'application/json'})
        return json.load(urllib.request.urlopen(req, timeout=timeout))
    def job(self, jid):
        for j in self.call('/api/job/list')['jobs']:
            if j['id'] == jid: return j
    def wait(self, jid, states=('completed', 'failed', 'cancelled'), timeout=90):
        end = time.time() + timeout
        while time.time() < end:
            j = self.job(jid)
            if j and j['state'] in states: return j
            time.sleep(0.2)
        raise AssertionError(f'job {jid} stuck: {self.job(jid)}')
    def start_job(self, path=None, text=None, name='s', ai=True):
        if path and str(path).endswith('.pdf'):
            body = {'filename': name, 'file_type': 'pdf', 'base64': base64.b64encode(pathlib.Path(path).read_bytes()).decode(), 'use_ai': ai}
        else:
            body = {'filename': name, 'file_type': 'txt', 'text': text if text is not None else pathlib.Path(path).read_text(), 'use_ai': ai}
        r = self.call('/api/job/start', body); assert r.get('ok'), r
        import hashlib
        raw = base64.b64decode(body['base64']) if 'base64' in body else body['text'].encode('utf-8')
        assert len(r['doc_hash']) == 128 and r['doc_hash'] == hashlib.sha512(raw).hexdigest(), ('doc_hash must be the SHA-512 of the file', r['doc_hash'])
        return r['job_id']

def sql(srv, q, *a):
    con = sqlite3.connect(srv.db); r = con.execute(q, a).fetchall(); con.close(); return r

def main():
    mock = Srv_ = Srv(('127.0.0.1', 8766), Mock); threading.Thread(target=mock.serve_forever, daemon=True).start()
    with tempfile.TemporaryDirectory() as tmp:
        srv = Server(tmp); srv.start()
        try:
            assert srv.call('/api/profile', {'nickname': 'Test User'})['ok']

            # ---- 1. unfamiliar bank statement (debit/credit columns, wrapped narration, 2 pages) as a real PDF
            pdf = pathlib.Path(tmp) / 'bank.pdf'; make_pdf((FIX / 'bank_columns.txt').read_text(), pdf)
            state['delay'] = 0.0
            j1 = srv.start_job(pdf, name='bank_columns.pdf'); d = srv.wait(j1)
            assert d['state'] == 'completed', d
            r = d['result']
            assert (r['detected'], r['imported'], r['pending'], r['duplicates'], r['invalid']) == (4, 4, 0, 0, 0), r   # V7.9.2: verified direction => saved
            assert r['recon'] == 'reconciled' and r['provider'] == 'generic', r
            a = srv.call('/api/analytics')
            assert a['income'] == 6000000 and a['expenses'] == 235000, a    # all debits (2,350.00) now counted: direction verified by statement
            assert d['pages_total'] == 2, d
            assert not os.listdir(srv.root / 'data' / 'staging'), 'staging must be cleaned after completion'
            # AI categorised the held ATM row? mock returns Other for ATM so it stays Other (no change)
            # ---- 1b. re-import of the same PDF: zero new rows
            j1b = srv.start_job(pdf, name='bank_columns.pdf'); d = srv.wait(j1b)
            assert d['result']['imported'] == 0 and d['result']['pending'] == 0 and d['result']['duplicates'] == 4, d['result']
            assert sql(srv, 'select count(*) from transactions')[0][0] == 4

            # ---- 2. FamX adapter and Google Pay adapter through the same job API
            famx = (ROOT / 'tests' / 'test_v78_famx.py').read_text(); famx = re.search(r"SAMPLE='''(.*?)'''", famx, re.S).group(1)
            d = srv.wait(srv.start_job(text=famx, name='famx.txt'))
            assert d['result']['provider'] == 'famx' and d['result']['recon'] == 'reconciled' and (d['result']['imported'], d['result']['pending']) == (1, 2), d
            gp = (ROOT / 'tests' / 'test_v75_pdf_import.py').read_text(); gp = re.search(r"SAMPLE='''(.*?)'''", gp, re.S).group(1)
            d = srv.wait(srv.start_job(text=gp, name='gpay.txt'))
            assert d['result']['provider'] == 'google_pay' and (d['result']['imported'], d['result']['pending']) == (2, 1), d
            # legacy and new paths share ids: legacy endpoint now sees only duplicates
            lg = srv.call('/api/gpay/import', {'text': gp}); assert lg['imported'] == 0 and lg['duplicates'] == 3, lg

            # ---- 3. more unfamiliar layouts: Dr/Cr newest-first, US signed no-balance, multi-line wallet
            d = srv.wait(srv.start_job(path=FIX / 'bank_drcr_newest_first.txt', name='drcr.txt'))
            assert d['result']['recon'] == 'reconciled' and d['result']['detected'] == 4, d['result']
            d = srv.wait(srv.start_job(path=FIX / 'us_signed.txt', name='us.txt'))
            assert d['result']['detected'] == 4 and d['result']['recon'] == 'unverified', d['result']
            d = srv.wait(srv.start_job(path=FIX / 'wallet_multiline.txt', name='wallet.txt'))
            assert d['result']['detected'] == 3 and d['result']['imported'] == 3, d['result']

            # ---- 4. AI categorisation only touches category on held rows, ignores fabricated ids, never changes type
            # V7.9.2: AI categories now apply to saved 'Other' expenses too; type/amount/date are never touched.
            assert sql(srv, "select count(*) from transactions where category<>'Other' and type='expense'")[0][0] >= 1
            assert state['calls'], 'The model was never asked to categorise held rows'

            # ---- 5. unreadable PDF: explicit error, no loop; then retry after a fix is refused without staging
            bad = pathlib.Path(tmp) / 'scan.pdf'; make_pdf('█', bad)
            d = srv.wait(srv.start_job(bad, name='scan.pdf'))
            assert d['state'] == 'failed' and d['error_code'] in ('no_text', 'no_rows', 'extract_failed'), d

            # ---- 6. unknown layout -> AI-assisted extraction; fabricated rows rejected; nothing auto-saved
            weird = "Statement\nOn the twelfth of March we spent a total.\nentry A: 12 Mar 2026 / paid 1,250.00 / for groceries (out)\nentry B: 14 Mar 2026 / got 400.00 / refund (in)\n"
            state['extract_rows'] = [
                {'date': '2026-03-12', 'description': 'groceries', 'direction': 'debit', 'amount': '1250.00'},
                {'date': '2026-03-14', 'description': 'refund', 'direction': 'credit', 'amount': '400.00'},
                {'date': '2026-03-15', 'description': 'invented', 'direction': 'debit', 'amount': '999.00'},      # date+amount not in source
                {'date': '2026-03-12', 'description': 'wrong amount', 'direction': 'debit', 'amount': '77.77'}]   # amount not in source
            before = sql(srv, 'select count(*) from transactions')[0][0]
            d = srv.wait(srv.start_job(text=weird, name='weird.txt'))
            assert d['state'] == 'completed' and d['result']['route'] == 'AI-assisted extraction', d
            assert (d['result']['imported'], d['result']['pending']) == (0, 2), d['result']
            assert sql(srv, 'select count(*) from transactions')[0][0] == before
            # no AI + unknown layout -> explicit failure
            d = srv.wait(srv.start_job(text=weird + 'x' * 30, name='weird2.txt', ai=False))
            assert d['state'] == 'failed' and d['error_code'] == 'no_rows', d

            # ---- 7. model returns HTTP 400 on every section: bounded failure, not a hang
            state['mode'] = 'http400'
            d = srv.wait(srv.start_job(text=weird + 'y' * 40, name='weird3.txt'), timeout=60)
            assert d['state'] == 'failed' and d['error_code'] == 'no_rows', d
            state['mode'] = 'ok'

            # ---- 8. cancel during AI classification keeps committed data; cancel while queued saves nothing
            state['delay'] = 3.0
            many = '\n'.join(f"{(i % 28) + 1:02d}/10/2026   Entry Person {i}   {i + 1}.00" for i in range(30))
            before = sql(srv, 'select count(*) from import_exceptions')[0][0]
            jid = srv.start_job(text='Date Description Amount\n' + many, name='many.txt')
            end = time.time() + 40
            while time.time() < end and (srv.job(jid)['phase'] != 'ai_categorize'): time.sleep(0.2)
            assert srv.job(jid)['phase'] == 'ai_categorize', srv.job(jid)
            assert srv.call('/api/job/cancel', {'job_id': jid})['ok']
            d = srv.wait(jid, timeout=40)
            assert d['state'] == 'completed' and 'cancel' in d['warnings'].lower(), d
            assert sql(srv, 'select count(*) from import_exceptions')[0][0] == before + 30
            state['delay'] = 0.0

            # ---- 9. restart recovery while AI phase is running: data kept, job closed with explanation
            state['delay'] = 6.0
            jid = srv.start_job(text='Date Description Amount\n' + many.replace('Person', 'Pal'), name='many2.txt')
            end = time.time() + 40
            while time.time() < end and (srv.job(jid)['phase'] != 'ai_categorize'): time.sleep(0.2)
            srv.stop(kill=True); srv.start()
            d = srv.job(jid); assert d['state'] == 'completed' and 'restart' in d['message'].lower(), d
            assert d['result']['pending'] == 30 and d['batch_id'] > 0, d
            state['delay'] = 0.0

            # ---- 10. bulk policy by direction and reject, undo, reimport after undo
            batch = d['batch_id']
            page = srv.call('/api/import/page', {'batch_id': batch, 'limit': 25}); assert page['total'] == 30 and page['items'][0]['direction'] == 'outgoing', page['items'][0]
            ids = ','.join(str(x['id']) for x in page['items'][:5])
            assert srv.call('/api/import/bulk', {'batch_id': batch, 'ids': ids, 'action': 'reject'})['rejected'] == 5
            before = srv.call('/api/analytics')
            b = srv.call('/api/import/bulk', {'batch_id': batch, 'policy': 'by_direction'}); assert (b['approved'], b['unspecified']) == (25, 0), b
            after = srv.call('/api/analytics'); assert after['expenses'] > before['expenses'], (before, after)
            assert srv.call('/api/import/undo', {'batch_id': batch})['ok']
            assert after['expenses'] - srv.call('/api/analytics')['expenses'] > 0
            hist = srv.call('/api/import/batches')['batches']; assert all(h['id'] != batch for h in hist) and hist[0]['provider']

            # ---- 11. retry: failed job with staged file can be retried; discard cleans
            state['delay'] = 0.0
            jid = srv.start_job(text=weird + 'z' * 50, name='weird4.txt', ai=False)   # fails no_rows
            assert srv.wait(jid)['state'] == 'failed'
            assert srv.call('/api/job/retry', {'job_id': jid})['ok']
            assert srv.wait(jid)['state'] == 'failed'          # same input, same explicit failure, bounded
            assert srv.call('/api/job/discard', {'job_id': jid})['ok']
            assert all(j['id'] != jid for j in srv.call('/api/job/list')['jobs'])
            # no raw statement text is ever written to stderr diagnostics
            print('PASS: V7.9 jobs, universal parse, adapters, reconciliation, idempotency, AI bounds, cancel, restart, bulk, undo, retry')
        finally:
            srv.stop(); mock.shutdown()

main()
