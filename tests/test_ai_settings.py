"""AI server settings: defaults, validation, persistence, API key header, connection test (mock servers)."""
import http.server,json,pathlib,socketserver,subprocess,tempfile,threading,time,urllib.request,urllib.error
root=pathlib.Path(__file__).resolve().parents[1]
seen=[]
class Mock(http.server.BaseHTTPRequestHandler):
 def do_GET(self):
  seen.append((self.path,self.headers.get('Authorization')))
  if self.path.startswith('/health'):data=b'{"status":"ok"}'
  elif self.path.startswith('/v1/models'):data=b'{"object":"list","data":[{"id":"Llama-3.1-8B-Instruct-Q4_K_M.gguf"}]}'
  else:self.send_error(404);return
  self.send_response(200);self.send_header('Content-Length',str(len(data)));self.end_headers();self.wfile.write(data)
 def log_message(self,*a):pass
class Server(socketserver.TCPServer):allow_reuse_address=True
def start(d):
 p=subprocess.Popen([str(root/'quillpenny-server'),str(root),str(pathlib.Path(d)/'t.db'),'18771'],stdout=subprocess.PIPE,stderr=subprocess.PIPE,text=True)
 line=p.stdout.readline();assert 'token=' in line,line;return p,line.split('token=')[1].strip()
def mk(token):
 def call(path,data=None):
  body=json.dumps(data).encode() if data is not None else None
  req=urllib.request.Request('http://127.0.0.1:18771'+path,data=body,headers={'X-Quillpenny-Token':token,'Content-Type':'application/json'},method='POST' if body is not None else 'GET')
  return json.load(urllib.request.urlopen(req,timeout=15))
 return call
with Server(('127.0.0.1',18772),Mock) as mock,tempfile.TemporaryDirectory() as d:
 threading.Thread(target=mock.serve_forever,daemon=True).start()
 proc,token=start(d);call=mk(token)
 try:
  s=call('/api/ai/settings');assert s=={'host':'127.0.0.1','port':8766,'context':8192,'token_scale':1,'has_key':False,'local':True},s
  assert call('/api/ai/test',{})['reachable'] is False  # nothing on 8766
  for bad in ({'host':'example.com','port':'18772','context':'8192'},{'host':'127.0.0.1','port':'0','context':'8192'},{'host':'127.0.0.1','port':'18772','context':'100'},{'host':'127.0.0.1','port':'18772','context':'8192','api_key':'a"b'}):
   assert call('/api/ai/settings',bad).get('ok') is False,bad
  assert call('/api/ai/settings',{'host':'localhost','port':'18772','context':'4096','api_key':'sk-test-123'})['ok']
  s=call('/api/ai/settings');assert s['port']==18772 and s['context']==4096 and s['has_key'] is True and s['local'] is True and 'sk-test-123' not in json.dumps(s),s
  t=call('/api/ai/test',{});assert t['reachable'] and t['ready'] and t['model']=='Llama-3.1-8B-Instruct-Q4_K_M.gguf',t
  st=call('/api/ai/status');assert st['state']=='ready' and st['model'].startswith('Llama'),st
  assert any(a=='Bearer sk-test-123' for _,a in seen),seen
  assert (pathlib.Path(d)/'ai_settings.json').exists()
  call('/api/quit',{});proc.wait(timeout=20)
  # persistence across restart
  proc,token=start(d);call=mk(token)
  assert call('/api/ai/settings')['port']==18772
  assert call('/api/ai/settings',{'host':'127.0.0.1','port':'18772','context':'4096','api_key':'','clear_key':'1'})['ok']
  assert call('/api/ai/settings')['has_key'] is False
  print('PASS: AI settings')
 finally:
  proc.terminate()
