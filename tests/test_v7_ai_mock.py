"""End-to-end local AI integration test: health, async reports, async extraction, SQLite."""
import http.server,json,pathlib,socketserver,subprocess,tempfile,threading,time,urllib.request
root=pathlib.Path(__file__).resolve().parents[1]
requests=[]
class Mock(http.server.BaseHTTPRequestHandler):
 def do_GET(self):
  data=b'{"object":"list","data":[{"id":"Mistral-7B-Instruct-v0.3-Q5_K_M.gguf","object":"model"}]}' if self.path.startswith('/v1/models') else b'{"status":"ok"}';self.send_response(200);self.send_header('Content-Length',str(len(data)));self.end_headers();self.wfile.write(data)
 def do_POST(self):
  n=int(self.headers.get('Content-Length','0'));body=json.loads(self.rfile.read(n));requests.append(body)
  prompt=body['messages'][1]['content']
  if 'Extract transactions' in prompt:
   content='[{"date":"2026-11-05","description":"Coffee","type":"expense","amount":"89.50","category":"Food"}]'
  else:
   assert 'Income INR' in prompt and 'expenses INR' in prompt,prompt
   content='Local mock summary: category spending is recorded. ₹123.45'
  time.sleep(.2)
  data=json.dumps({'choices':[{'message':{'role':'assistant','content':content}}]}).encode()
  self.send_response(200);self.send_header('Content-Length',str(len(data)));self.end_headers();self.wfile.write(data)
 def log_message(self,*args):pass
class Server(socketserver.TCPServer):allow_reuse_address=True
with Server(('127.0.0.1',8766),Mock) as mock,tempfile.TemporaryDirectory() as d:
 threading.Thread(target=mock.serve_forever,daemon=True).start()
 proc=subprocess.Popen([str(root/'quillpenny-server'),str(root),str(pathlib.Path(d)/'test.db'),'18770'],stdout=subprocess.PIPE,stderr=subprocess.PIPE,text=True)
 try:
  line=proc.stdout.readline();assert 'token=' in line,line;token=line.split('token=')[1].strip()
  def call(path,data=None):
   body=json.dumps(data).encode() if data is not None else None
   req=urllib.request.Request('http://127.0.0.1:18770'+path,data=body,headers={'X-Quillpenny-Token':token,'Content-Type':'application/json'},method='POST' if body is not None else 'GET')
   return json.load(urllib.request.urlopen(req,timeout=10))
  def await_job():
   for i in range(50):
    result=call('/api/ai/job')
    if result['state']=='complete':return result
    assert result['state']=='running',result
    assert call('/api/health')['ok'] # financial server remains responsive
    time.sleep(.1)
   raise AssertionError('AI job did not complete')
  st=call('/api/ai/status');assert st['state']=='ready' and st['model']=='Mistral-7B-Instruct-v0.3-Q5_K_M.gguf',st
  assert call('/api/transactions',{'date':'2026-11-06','description':'Food','type':'expense','category':'Food','amount':'123.45','notes':''})['ok']
  assert call('/api/ai/generate',{})['state']=='running'
  await_job()
  assert 'Local mock summary' in call('/api/reports')['reports'][0]['body']
  assert call('/api/ai/extract',{'text':'Statement: 2026-11-05 Coffee 89.50 debit. 2026-11-06 Lunch 120 debit.'})['state']=='running'
  result=await_job();assert json.loads(result['result'])[0]['amount']=='89.50',result
  assert len(call('/api/transactions')['transactions'])==1,'AI extracted records must not be saved automatically'
  print('PASS: model readiness, async generation, responsive C backend, persisted report, async extraction, no auto-import')
 finally:
  proc.terminate();proc.wait(timeout=4);mock.shutdown()
