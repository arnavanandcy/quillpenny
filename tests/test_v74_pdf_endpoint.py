import base64,json,os,re,subprocess,tempfile,time,urllib.request,signal
from pathlib import Path
root=Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as td:
 db=Path(td)/'ledger.db'; port=18876
 proc=subprocess.Popen([str(root/'quillpenny-server'),str(root),str(db),str(port)],cwd=root,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,text=True,bufsize=1)
 try:
  token=None
  for _ in range(20):
   line=proc.stdout.readline()
   if not line: break
   match=re.search(r'token=([a-zA-Z0-9]+)',line)
   if match:token=match.group(1);break
  assert token,'No server token received'
  pdf=(root/'samples'/'TEST_TEXT_STATEMENT.pdf').read_bytes()
  data=json.dumps({'base64':base64.b64encode(pdf).decode()}).encode()
  req=urllib.request.Request(f'http://127.0.0.1:{port}/api/pdf/extract',data=data,headers={'Content-Type':'application/json','X-Quillpenny-Token':token},method='POST')
  result=json.load(urllib.request.urlopen(req,timeout=20))
  assert result.get('ok'),result
  assert len(result['text'])>25
  print('PASS: real PDF text extraction through C endpoint and Poppler; bytes:',len(result['text']))
 finally:
  proc.terminate();proc.wait(timeout=5)
