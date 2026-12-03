"""Synthetic V7.6 integration test; no private data."""
import subprocess,tempfile,pathlib,urllib.request,json,sqlite3
ROOT=pathlib.Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as temp:
 db=pathlib.Path(temp)/'test.db'
 proc=subprocess.Popen([str(ROOT/'quillpenny-server'),str(ROOT),str(db),'18879'],stdout=subprocess.PIPE,stderr=subprocess.PIPE,text=True)
 try:
  token=proc.stdout.readline().split('token=')[1].strip()
  def api(route,data=None):
   payload=json.dumps(data,ensure_ascii=False).encode() if data is not None else None
   req=urllib.request.Request('http://127.0.0.1:18879'+route,data=payload,headers={'X-Quillpenny-Token':token,'Content-Type':'application/json'},method='PUT' if route.startswith('/api/transactions/') else None)
   return json.load(urllib.request.urlopen(req,timeout=40))
  sample='Transaction statement\nDate & time Transaction details Amount\n'
  for i in range(300):
   sample+=f'06 May, 2026    Paid to Example Person {i}                     ₹{i+1}.00\n05:50 PM         UPI Transaction ID: {600000000000+i}\n'
  result=api('/api/gpay/import',{'text':sample})
  assert result['pending']==300,result
  batch=result['batch_id']
  assert api('/api/gpay/page',{'batch_id':batch,'limit':25,'offset':0})['total']==300
  page=api('/api/gpay/page',{'batch_id':batch,'limit':25,'offset':275})
  assert len(page['items'])==25 and page['total']==300
  assert api('/api/gpay/page',{'batch_id':batch,'limit':25,'offset':0,'search':'Example Person 299'})['total']==1
  before=api('/api/analytics')
  b=api('/api/gpay/bulk',{'batch_id':batch})
  assert (b['approved'],b['unspecified'])==(300,300),b
  assert api('/api/analytics')==before,'Unspecified altered financial analytics'
  assert api('/api/gpay/page',{'batch_id':batch})['total']==0
  assert api('/api/gpay/bulk',{'batch_id':batch})['approved']==0
  con=sqlite3.connect(db)
  assert con.execute("select count(*) from transactions where type='unspecified'").fetchone()[0]==300
  assert con.execute('select count(*) from import_direction').fetchone()[0]==300
  assert con.execute('select count(*) from import_actions').fetchone()[0]==2
  one=con.execute("select id from transactions where type='unspecified' order by id limit 1").fetchone()[0]
  con.close()
  assert api('/api/transactions/'+str(one),{'date':'2026-05-06','description':'Paid to Example Person 0','type':'expense','amount':'1.00','category':'Other','notes':'Verified by user'})['ok']
  assert api('/api/analytics')['expenses']==100
  assert api('/api/gpay/undo',{'batch_id':batch})['ok'] is False, 'Undo should protect edited records'
  # Restore original classification to permit batch rollback.
  assert api('/api/transactions/'+str(one),{'date':'2026-05-06','description':'Paid to Example Person 0','type':'unspecified','amount':'1.00','category':'Other','notes':'Restored'})['ok']

  assert api('/api/gpay/undo',{'batch_id':batch})['ok']
  assert api('/api/analytics')==before
  assert api('/api/gpay/import',{'text':sample})['pending']==300
  print('PASS: 300 synthetic records, paging, search, bulk unspecified, idempotency, analytics exclusion, direction, undo, reimport')
 finally:
  proc.terminate();proc.wait(timeout=5)
