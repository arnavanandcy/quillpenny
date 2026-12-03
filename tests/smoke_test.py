import json, os, pathlib, re, socket, subprocess, tempfile, time, urllib.request
root=pathlib.Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as d:
    p=subprocess.Popen([str(root/'quillpenny-server'),str(root),str(pathlib.Path(d)/'test.db'),'18765'],stdout=subprocess.PIPE,stderr=subprocess.PIPE,text=True)
    try:
        line=p.stdout.readline().strip(); assert 'token=' in line,line
        token=line.split('token=')[1]
        def request(path,method='GET',data=None):
            req=urllib.request.Request('http://127.0.0.1:18765'+path,data=json.dumps(data).encode() if data is not None else None,method=method,headers={'X-Quillpenny-Token':token,'Content-Type':'application/json'})
            with urllib.request.urlopen(req,timeout=5) as r:return json.load(r)
        assert request('/api/health')['ok']
        assert request('/api/profile')['exists'] is False
        assert request('/api/profile','POST',{'nickname':'Test User'})['ok']
        assert request('/api/profile')['nickname']=='Test User'
        for typ,amount in [('income','1200.00'),('expense','249.50'),('refund','50.00'),('transfer','500.00')]:
            assert request('/api/transactions','POST',{'date':'2026-10-27','description':typ,'type':typ,'category':'Food','amount':amount})['ok']
        a=request('/api/analytics');assert (a['income'],a['expenses'],a['refunds'],a['transfers'],a['net'])==(120000,24950,5000,50000,100050),a
        assert request('/api/budgets','POST',{'month':'2026-10','category':'Food','amount':'500.00'})['ok']
        assert request('/api/budgets')['budgets'][0]['spent']==24950
        assert request('/api/insights/local','POST',{})['ok']
        assert len(request('/api/reports')['reports'])==1
        assert request('/api/transactions','POST',{'date':'2026-02-30','description':'bad','type':'expense','amount':'12.00'})['ok'] is False
        assert len(request('/api/transactions')['transactions'])==4
        print('PASS: backend health, profile, transactions, validation, analytics, budgets, C report, SQLite persistence')
    finally:
        p.terminate();p.wait(timeout=3)
