"""Scale regression with SYNTHETIC statements shaped like the reference targets in the handoff:
a 54-page / 484-identifier Google Pay-style PDF with header totals, and an 83-row FamX-style statement.
Real private PDFs are not available here; run the same flow on them on the owner's machine."""
import base64, json, os, pathlib, random, subprocess, sys, tempfile, time, urllib.request, sqlite3
ROOT = pathlib.Path(__file__).resolve().parents[1]; PORT = 18992
random.seed(7)
def fmt(p): return f'{p // 100:,}.{p % 100:02d}'
def inr_group(p):  # Indian grouping for header like the real statement
    s = f'{p // 100}'; head, tail = s[:-3], s[-3:]
    if head:
        parts = []
        while len(head) > 2: parts.insert(0, head[-2:]); head = head[:-2]
        if head: parts.insert(0, head)
        s = ','.join(parts) + ',' + tail
    return f'{s}.{p % 100:02d}'

# ---- Google Pay-style, 484 transactions over 54 pages
rows, sent, recv, topups = [], 0, 0, 0
names = ['Blinkit', 'Swiggy Instamart', 'Uber India', 'Rapido', 'Sample Stationery', 'Test Friend', 'Metro Recharge', 'Corner Store']
months = ['Jan', 'Feb', 'Mar', 'Apr', 'May', 'Jun', 'Jul', 'Aug', 'Sep', 'Oct']
for i in range(484):
    paise = random.randint(1000, 600000); d = f'{(i % 27) + 1:02d} {months[(i // 49) % 10]}, 2026'
    kind = random.choice(['paid', 'paid', 'paid', 'recv', 'topup'] )
    if kind == 'paid': desc = f'Paid to {random.choice(names)}'; sent += paise
    elif kind == 'recv': desc = f'Received from {random.choice(names)}'; recv += paise
    else: desc = 'Top-up to UPI Lite'; topups += 1
    rows.append((d, desc, paise, 600000000000 + i))
header = f'Transaction statement period\n01 Jan 2026 - 31 Oct 2026     Sent ₹{inr_group(sent)}     Received ₹{inr_group(recv)}\n\nDate & time   Transaction details   Amount\n'
pages = []
for p in range(54):
    chunk = rows[p * 9:(p + 1) * 9] if p < 53 else rows[p * 9:]
    t = (header if p == 0 else '')
    for d, desc, paise, uid in chunk:
        t += f'{d}    {desc:<40} ₹{fmt(paise)}\n05:50 PM         UPI Transaction ID: {uid}\n                Paid by Example Bank\n'
    t += f'Page {p + 1} of 54'
    pages.append(t)
gp_text = '\f'.join(pages)

# ---- FamX-style, 83 rows newest first with running balances
opening, bal, fam, dep, wd = 21507, 21507, [], 0, 0
ev = []
for i in range(83):
    amt = random.randint(500, 400000) if i % 3 else random.randint(500, 4000)
    inn = (i % 4 == 0)
    ev.append((i, amt, inn))
# make totals deterministic and balance never negative
for i, amt, inn in ev:
    if not inn and amt > bal: amt = max(100, bal // 2) if bal > 200 else 100; inn = bal <= 200
    bal += amt if inn else -amt; dep += amt if inn else 0; wd += 0 if inn else amt
    fam.append((i, amt, inn, bal))
closing = bal
lines = ['Opening Balance        Total Deposit       Total Withdrawn       Closing Balance', '', f'  ₹{fmt(opening)}              +₹{fmt(dep)}            -₹{fmt(wd)}              ₹{fmt(closing)}', '', 'Date & Time         Transaction Details                       Amount       Closing balance', '']
for i, amt, inn, b in reversed(fam):
    lines += [f'{(i % 27) + 1:02d} Nov 2026         {"From" if inn else "To"} Sample Party {i:02d}                    ₹{fmt(amt)}       ₹{fmt(b)}', f'10:{i % 60:02d} AM            Txn ID: FX{i:06d}', '']
pg, cur = [], []
for ln in lines:
    cur.append(ln)
    if len(cur) >= 57 and ln == '': pg.append(cur); cur = []
if cur: pg.append(cur)
famx_text = '\f'.join('\n'.join(c) + f'\nPage {i + 1} of {len(pg)}\n' for i, c in enumerate(pg))

def make_pdf(text, path):
    from reportlab.lib.pagesizes import A4, landscape
    from reportlab.pdfgen import canvas
    from reportlab.pdfbase import pdfmetrics
    from reportlab.pdfbase.ttfonts import TTFont
    if 'DJM' not in pdfmetrics.getRegisteredFontNames(): pdfmetrics.registerFont(TTFont('DJM', __import__('os').path.join(__import__('os').path.dirname(__import__('os').path.abspath(__file__)),'fonts','DejaVuSansMono.ttf')))
    w, h = landscape(A4); c = canvas.Canvas(str(path), pagesize=(w, h))
    for page in text.split('\f'):
        t = c.beginText(20, h - 25); t.setFont('DJM', 7); t.setLeading(8.2)
        for line in page.split('\n'): t.textLine(line)
        c.drawText(t); c.showPage()
    c.save()

with tempfile.TemporaryDirectory() as tmp:
    tmp = pathlib.Path(tmp); root = tmp / 'root'; (root / 'data').mkdir(parents=True); os.symlink(ROOT / 'web', root / 'web')
    proc = subprocess.Popen([str(ROOT / 'quillpenny-server'), str(root), str(tmp / 'l.db'), str(PORT)], stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    try:
        token = proc.stdout.readline().split('token=')[1].strip()
        def call(path, data=None):
            r = urllib.request.Request(f'http://127.0.0.1:{PORT}{path}', data=json.dumps(data, ensure_ascii=False).encode() if data is not None else None, headers={'X-Quillpenny-Token': token, 'Content-Type': 'application/json'})
            return json.load(urllib.request.urlopen(r, timeout=60))
        def run(pdf, name):
            t0 = time.time(); jid = call('/api/job/start', {'filename': name, 'file_type': 'pdf', 'base64': base64.b64encode(pdf.read_bytes()).decode(), 'use_ai': False})['job_id']
            while True:
                j = [x for x in call('/api/job/list')['jobs'] if x['id'] == jid][0]
                if not j['active']: return j, time.time() - t0
                assert time.time() - t0 < 120, j
                time.sleep(0.2)
        gp = tmp / 'gp.pdf'; make_pdf(gp_text, gp)
        j, secs = run(gp, 'gpay_like.pdf'); r = j['result']
        assert j['state'] == 'completed', j
        assert r['provider'] == 'google_pay' and r['detected'] == 484 and r['recon'] == 'reconciled', r
        assert (r['gross_out'], r['gross_in']) == (sent, recv), (r, sent, recv)
        assert j['pages_total'] == 54, j
        j2, _ = run(gp, 'gpay_like.pdf'); assert j2['result']['imported'] == 0 and j2['result']['pending'] == 0 and j2['result']['duplicates'] == 484, j2['result']
        con = sqlite3.connect(tmp / 'l.db'); n_tx = con.execute('select count(*) from transactions').fetchone()[0]
        assert n_tx == r['imported'] and r['imported'] + r['pending'] == 484, (n_tx, r)
        print(f'  Google Pay-style: 484 detected / 54 pages / reconciled in {secs:.1f}s; {r["imported"]} auto-saved, {r["pending"]} held; reimport added 0')
        fx = tmp / 'fx.pdf'; make_pdf(famx_text, fx)
        j, secs = run(fx, 'famx_like.pdf'); r = j['result']
        assert j['state'] == 'completed' and r['provider'] == 'famx' and r['detected'] == 83 and r['recon'] == 'reconciled', j
        j2, _ = run(fx, 'famx_like.pdf'); assert j2['result']['imported'] == 0 and j2['result']['duplicates'] == 83, j2['result']
        print(f'  FamX-style: 83 detected, reconciled, {r["imported"]} auto-saved, {r["pending"]} held; reimport added 0')
        print('PASS: scale regression on synthetic 54-page/484-row and 83-row statements')
    finally:
        proc.terminate(); proc.wait(timeout=5)
