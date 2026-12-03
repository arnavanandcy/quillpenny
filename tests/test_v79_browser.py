"""V7.9 browser test: upload a PDF, leave the Import page while the job runs, come back, review, approve."""
import http.server, json, os, pathlib, socketserver, subprocess, sys, tempfile, threading, time, urllib.request
ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tests'))
PORT = 18991
state = {'delay': 4.0}
class Mock(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        d = b'{"status":"ok"}'; self.send_response(200); self.send_header('Content-Length', str(len(d))); self.end_headers(); self.wfile.write(d)
    def do_POST(self):
        n = int(self.headers.get('Content-Length', '0')); body = json.loads(self.rfile.read(n)); time.sleep(state['delay'])
        user = body['messages'][1]['content']
        rows = [{'id': int(l.split(':')[0]), 'category': 'Other'} for l in user.strip().splitlines() if ':' in l]
        d = json.dumps({'choices': [{'message': {'content': json.dumps(rows)}}]}).encode()
        self.send_response(200); self.send_header('Content-Length', str(len(d))); self.end_headers(); self.wfile.write(d)
    def log_message(self, *a): pass
class Srv(socketserver.ThreadingTCPServer): allow_reuse_address = True; daemon_threads = True

def make_pdf(text, path):
    from reportlab.lib.pagesizes import A4, landscape
    from reportlab.pdfgen import canvas
    from reportlab.pdfbase import pdfmetrics
    from reportlab.pdfbase.ttfonts import TTFont
    if 'DJM' not in pdfmetrics.getRegisteredFontNames(): pdfmetrics.registerFont(TTFont('DJM', __import__('os').path.join(__import__('os').path.dirname(__import__('os').path.abspath(__file__)),'fonts','DejaVuSansMono.ttf')))
    w, h = landscape(A4); c = canvas.Canvas(str(path), pagesize=(w, h))
    for page in text.split('\f'):
        t = c.beginText(20, h - 30); t.setFont('DJM', 7.5); t.setLeading(9.5)
        for line in page.split('\n'): t.textLine(line)
        c.drawText(t); c.showPage()
    c.save()

mock = Srv(('127.0.0.1', 8766), Mock); threading.Thread(target=mock.serve_forever, daemon=True).start()
from playwright.sync_api import sync_playwright
with tempfile.TemporaryDirectory() as tmp:
    tmp = pathlib.Path(tmp); root = tmp / 'root'; (root / 'data').mkdir(parents=True); os.symlink(ROOT / 'web', root / 'web')
    pdf = tmp / 'statement.pdf'
    lines = ['Date        Narration                              Withdrawal Amt.    Deposit Amt.     Closing Balance']
    bal = 1000000
    for i in range(1, 41):
        amt = 10000 + i * 100
        if i % 5 == 0: bal += amt; lines.append(f'{(i%28)+1:02d}/10/2026  PAYMENT FROM FRIEND {i:03d}                                    {amt/100:,.2f}      {bal/100:,.2f}')
        else: bal -= amt; lines.append(f'{(i%28)+1:02d}/10/2026  PAYMENT TO PERSON {i:03d}                       {amt/100:,.2f}                       {bal/100:,.2f}')
    make_pdf('\n'.join(lines) + '\nPage 1 of 1', pdf)
    proc = subprocess.Popen([str(ROOT / 'quillpenny-server'), str(root), str(tmp / 'l.db'), str(PORT)], stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    try:
        token = proc.stdout.readline().split('token=')[1].strip()
        req = urllib.request.Request(f'http://127.0.0.1:{PORT}/api/profile', data=json.dumps({'nickname': 'Browser Tester'}).encode(), headers={'X-Quillpenny-Token': token, 'Content-Type': 'application/json'}); urllib.request.urlopen(req)
        errors = []
        with sync_playwright() as p:
            b = p.chromium.launch(); pg = b.new_page(viewport={'width': 1400, 'height': 900})
            pg.on('pageerror', lambda e: errors.append(str(e))); pg.on('console', lambda m: errors.append(m.text) if m.type == 'error' else None)
            pg.goto(f'http://127.0.0.1:{PORT}/?token={token}'); pg.wait_for_selector('.navbtn')
            pg.click('[data-page=import]'); pg.wait_for_selector('#csvfile', state='attached')
            body = pg.inner_text('body'); assert 'Review pending Google Pay' not in body and 'GOOGLE PAY / AUTOMATIC' not in body
            assert 'Review pending transactions' in body and 'Import history' in body
            pg.set_input_files('#csvfile', str(pdf)); pg.click('#parsecsv')
            pg.wait_for_selector('#jobCard .jobcard', timeout=15000)
            # AI phase is slow (mock delay): wait for it, then navigate away and back
            pg.wait_for_function("document.querySelector('#jobCard')?.innerText.includes('The AI')", timeout=30000)
            t = pg.inner_text('#jobCard'); assert 'candidate rows' in t and 'AI 0/' in t.replace('AI 0/', 'AI 0/'), t
            pg.click('[data-page=overview]'); pg.wait_for_selector('#importBanner', timeout=8000)
            assert 'in progress' in pg.inner_text('#importBanner'); assert 'IMPORT' in pg.inner_text('#notice')
            pg.reload(); pg.wait_for_selector('.navbtn'); pg.click('[data-page=import]')
            pg.wait_for_selector('#jobCard .jobcard', timeout=15000)       # job state restored after a full reload
            pg.wait_for_function("document.querySelector('#jobCard')?.innerText.includes('Import complete')", timeout=120000)
            assert '40 detected' in pg.inner_text('#jobCard').replace('\n', ' ') or '40' in pg.inner_text('#jobCard')
            # review queue opens automatically or via button
            pg.click('#reviewGpay'); pg.wait_for_selector('#gpayApproveAll', timeout=15000)
            rows = pg.locator('tr[data-gpay]').count(); assert 0 < rows <= 25, rows       # paginated, not hundreds of rows
            pg.screenshot(path=str(tmp / 'review.png'))
            pg.select_option('#gpayPolicy', 'by_direction')
            pg.select_option('#gpayBatchSelect', index=1)
            pg.wait_for_selector('#gpayApproveAll'); pg.once('dialog', lambda d: d.accept()); pg.click('#gpayApproveAll')
            pg.wait_for_function("document.querySelector('#gpayStatus')?.innerText.startsWith('0 matching')", timeout=15000)
            pg.click('[data-page=overview]'); time.sleep(1.0)
            assert pg.locator('#importBanner').count() == 0
            text = pg.inner_text('#main'); assert '₹' in text
            b.close()
        assert not [e for e in errors if 'favicon' not in e and 'Failed to load resource' not in e], errors
        print('PASS: browser upload, live job card, navigation/reload persistence, banner, paginated review, bulk approve, overview refresh')
    finally:
        proc.terminate(); proc.wait(timeout=5); mock.shutdown()
