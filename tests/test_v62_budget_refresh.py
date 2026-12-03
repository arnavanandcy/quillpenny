"""V6.2 regression: budgets include prior and newly saved manual entries without double counting."""
import json,pathlib,subprocess,tempfile,urllib.request
root=pathlib.Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as tmp:
 p=subprocess.Popen([str(root/'quillpenny-server'),str(root),str(pathlib.Path(tmp)/'ledger.db'),'18783'],stdout=subprocess.PIPE,stderr=subprocess.PIPE,text=True)
 try:
  token=p.stdout.readline().split('token=')[1].strip()
  def call(path,method='GET',body=None):
   req=urllib.request.Request('http://127.0.0.1:18783'+path,method=method,data=json.dumps(body).encode() if body is not None else None,headers={'X-Quillpenny-Token':token,'Content-Type':'application/json'})
   with urllib.request.urlopen(req,timeout=5) as r:return json.load(r)
  old={'date':'2026-11-01','description':'Prior health expense','type':'expense','category':'Health','amount':'11000.00'}
  new={'date':'2026-11-06','description':'Medication','type':'expense','category':'Health','amount':'1234.00'}
  call('/api/profile','POST',{'nickname':'V62 Test'})
  call('/api/transactions','POST',old)
  call('/api/budgets','POST',{'month':'2026-11','category':'Health','amount':'1234.00'})
  assert call('/api/budgets')['budgets'][0]['spent']==1100000
  call('/api/transactions','POST',new)
  for _ in range(3):assert call('/api/budgets')['budgets'][0]['spent']==1223400
  rows=call('/api/transactions')['transactions']
  assert sum(t['amount_minor'] for t in rows if t['type']=='expense' and t['category']=='Health' and t['date'].startswith('2026-11'))==1223400
  mid=next(t['id'] for t in rows if t['description']=='Medication')
  call('/api/transactions/'+str(mid),'PUT',{**new,'category':'Bills'})
  assert call('/api/budgets')['budgets'][0]['spent']==1100000
  call('/api/transactions/'+str(mid),'DELETE')
  assert call('/api/budgets')['budgets'][0]['spent']==1100000
  print('PASS: prior expense + new expense, repeated refresh, category edit, deletion, no double count')
 finally:p.terminate();p.wait(timeout=5)
