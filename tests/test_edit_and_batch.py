import pathlib,subprocess,tempfile,urllib.request,json
root=pathlib.Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as d:
 p=subprocess.Popen([str(root/'quillpenny-server'),str(root),d+'/db.sqlite','18768'],stdout=subprocess.PIPE,stderr=subprocess.PIPE,text=True)
 try:
  token=p.stdout.readline().split('token=')[1].strip()
  def req(path,method='GET',payload=None):
   q=urllib.request.Request('http://127.0.0.1:18768'+path,method=method,data=json.dumps(payload).encode() if payload is not None else None,headers={'X-Quillpenny-Token':token,'Content-Type':'application/json'})
   with urllib.request.urlopen(q,timeout=5) as r:return json.load(r)
  row={'date':'2026-10-27','description':'Coffee','type':'expense','amount':'40.00','category':'Food'}
  assert req('/api/import/batch','POST',{'records':[row,row]})['imported']==2
  ids=[x['id'] for x in req('/api/transactions')['transactions']]
  assert req('/api/transactions/'+str(ids[0]),'PUT',{**row,'amount':'75.50','description':'Coffee updated'})['ok']
  assert any(x['amount_minor']==7550 for x in req('/api/transactions')['transactions'])
  bad={**row,'amount':'garbage'}
  assert req('/api/import/batch','POST',{'records':[row,bad]})['ok'] is False
  assert len(req('/api/transactions')['transactions'])==2
  print('PASS: atomic CSV batch rollback and transaction editing')
 finally:p.terminate();p.wait()
