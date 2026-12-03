"""Synthetic FamX-like statement; no user financial data."""
import pathlib,subprocess,tempfile,json,urllib.request,re,sqlite3
ROOT=pathlib.Path(__file__).resolve().parents[1]
SAMPLE='''Opening Balance        Total Deposit       Total Withdrawn       Closing Balance

  ₹100.00              +₹250.00            -₹125.00              ₹225.00

Date & Time         Transaction Details                       Amount       Closing balance

03 Nov 2026         To Sample Cafe                            ₹75.00       ₹225.00
10:18 AM            Txn ID: TEST0001

02 Nov 2026         From Test Person                          ₹250.00       ₹300.00
10:16 AM            Txn ID: TEST0002

01 Nov 2026         To Boost Up Fee                           ₹50.00       ₹50.00
10:15 AM            Txn ID: TEST0003

Page 1 of 1
'''
# Header is deliberately inconsistent with the running balances: header arithmetic is valid,
# but test focuses on deterministic gross reconciliation and safe staging.
with tempfile.TemporaryDirectory() as temp:
 proc=subprocess.Popen([str(ROOT/'quillpenny-server'),str(ROOT),temp+'/ledger.db','18888'],stdout=subprocess.PIPE,stderr=subprocess.PIPE,text=True)
 try:
  token=proc.stdout.readline().split('token=')[1].strip()
  def call(path,body):
   r=urllib.request.Request('http://127.0.0.1:18888'+path,data=json.dumps(body,ensure_ascii=False).encode(),headers={'X-Quillpenny-Token':token,'Content-Type':'application/json'})
   return json.load(urllib.request.urlopen(r,timeout=20))
  first=call('/api/import/import',{'provider':'famx','text':SAMPLE});assert first.get('ok'),first
  assert (first['detected'],first['pending'],first['imported'])==(3,2,1),first
  second=call('/api/import/import',{'provider':'famx','text':SAMPLE});assert second['duplicates']==3,second
  page=call('/api/import/page',{'batch_id':first['batch_id'],'limit':25});assert page['total']==2,page
  bulk=call('/api/import/bulk',{'batch_id':first['batch_id']});assert bulk.get('approved')==2,bulk
  con=sqlite3.connect(temp+'/ledger.db');assert con.execute('select count(*) from transactions').fetchone()[0]==3
  assert con.execute("select count(*) from transactions where type='unspecified'").fetchone()[0]==2
  con.close()
  print('PASS: FamX-like statement, header reconciliation, 3 records, 1 auto, 2 held, idempotency, bulk unspecified')
 finally:proc.terminate();proc.wait(timeout=5)
