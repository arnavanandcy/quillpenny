"""Regression: manually recorded entries and CSV imports share all financial projections."""
import json, pathlib, subprocess, tempfile, urllib.request
root=pathlib.Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as d:
    proc=subprocess.Popen([str(root/'quillpenny-server'),str(root),str(pathlib.Path(d)/'ledger.db'),'18769'],stdout=subprocess.PIPE,stderr=subprocess.PIPE,text=True)
    try:
        token=proc.stdout.readline().split('token=')[1].strip()
        def call(path,method='GET',body=None):
            request=urllib.request.Request('http://127.0.0.1:18769'+path,method=method,data=json.dumps(body).encode() if body is not None else None,headers={'X-Quillpenny-Token':token,'Content-Type':'application/json'})
            with urllib.request.urlopen(request,timeout=5) as res:return json.load(res)
        call('/api/profile','POST',{'nickname':'Regression'})
        assert call('/api/budgets','POST',{'month':'2026-11','category':'Bills','amount':'10000.00'})['ok']
        future={'date':'2026-11-20','description':'CSV future expense','type':'expense','category':'Food','amount':'200.00'}
        assert call('/api/import/batch','POST',{'records':[future]})['imported']==1
        manual={'date':'2026-11-06','description':'Manual electricity bill','type':'expense','category':'Bills','amount':'8000.00'}
        assert call('/api/transactions','POST',manual)['ok']
        rows=call('/api/transactions')['transactions']
        assert len(rows)==2
        assert {r['source'] for r in rows}=={'csv','manual'}
        assert next(r for r in rows if r['source']=='manual')['amount_minor']==800000
        a=call('/api/analytics')
        assert a['expenses']==820000,a
        assert {r['category']:r['amount'] for r in a['categories']}=={'Bills':800000,'Food':20000},a
        assert next(m for m in a['months'] if m['month']=='2026-11')['expenses']==820000,a
        b=call('/api/budgets')['budgets'][0]
        assert b['category']=='Bills' and b['spent']==800000,b
        # Editing must update month, category, chart and budget.
        mid=next(r['id'] for r in rows if r['source']=='manual')
        assert call('/api/transactions/'+str(mid),'PUT',{**manual,'category':'Food','amount':'6000.00'})['ok']
        a=call('/api/analytics')
        assert a['expenses']==620000 and {r['category']:r['amount'] for r in a['categories']}=={'Food':620000},a
        assert call('/api/budgets')['budgets'][0]['spent']==0
        assert call('/api/transactions/'+str(mid),'DELETE')['ok']
        assert call('/api/analytics')['expenses']==20000
        print('PASS: manual + CSV unify in analytics, monthly timeline, category charts, budgets; edit/delete recalculate')
    finally:
        proc.terminate();proc.wait(timeout=3)
