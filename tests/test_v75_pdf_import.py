"""V7.5 synthetic offline regression; never embeds private statements."""
import subprocess, tempfile, pathlib, urllib.request, json, sqlite3
ROOT=pathlib.Path(__file__).resolve().parents[1]
SAMPLE='''Transaction statement
Date & time Transaction details Amount
06 May, 2026    Paid to Example Cafe                     ₹123.40
05:50 PM         UPI Transaction ID: 600000000001
                Paid by Example Bank
07 May, 2026    Received from Example Person            ₹500
08:15 AM         UPI Transaction ID: 600000000002
                Paid to Example Bank
08 May, 2026    Top-up to UPI Lite                      ₹250
09:10 AM         UPI Transaction ID: 600000000003
                Paid by Example Bank
Page 1 of 1
'''
with tempfile.TemporaryDirectory() as tmp:
    db=pathlib.Path(tmp)/'test.db'
    p=subprocess.Popen([str(ROOT/'quillpenny-server'),str(ROOT),str(db),'18867'],stdout=subprocess.PIPE,stderr=subprocess.PIPE,text=True)
    try:
        token=p.stdout.readline().split('token=')[1].strip()
        def api(route,data=None):
            payload=json.dumps(data,ensure_ascii=False).encode() if data is not None else None
            req=urllib.request.Request('http://127.0.0.1:18867'+route,data=payload,headers={'X-Quillpenny-Token':token,'Content-Type':'application/json'})
            return json.load(urllib.request.urlopen(req,timeout=30))
        r=api('/api/gpay/import',{'text':SAMPLE})
        assert (r['detected'],r['imported'],r['pending'],r['topups'])==(3,2,1,1),r
        assert api('/api/analytics')['expenses']==12340
        assert api('/api/analytics')['transfers']==25000
        r2=api('/api/gpay/import',{'text':SAMPLE})
        assert (r2['imported'],r2['duplicates'])==(0,3),r2
        pending=api('/api/gpay/exceptions')['exceptions']
        assert len(pending)==1
        assert api('/api/gpay/resolve',{'id':pending[0]['id'],'action':'approve','type':'income','category':'Other'})['ok']
        assert api('/api/analytics')['income']==50000
        assert api('/api/gpay/undo',{'batch_id':r['batch_id']})['ok']
        assert api('/api/analytics')['income']==0
        assert api('/api/analytics')['expenses']==0
        assert len(api('/api/gpay/exceptions')['exceptions'])==0
        assert len(api('/api/gpay/batches')['batches'])==1
        print('PASS: C parser, paise, transfer, pending, approval, idempotency, rollback')
    finally:
        p.terminate();p.wait(timeout=5)
