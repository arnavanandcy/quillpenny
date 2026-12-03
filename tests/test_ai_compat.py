"""Compatibility with servers that reject enable_thinking, and the answer-length setting (mock server)."""
import http.server,json,pathlib,socketserver,subprocess,tempfile,threading,time,urllib.request
root=pathlib.Path(__file__).resolve().parents[1]
posts=[];reject={'on':True}
class Mock(http.server.BaseHTTPRequestHandler):
 def send(s,code,data):
  s.send_response(code);s.send_header('Content-Length',str(len(data)));s.end_headers();s.wfile.write(data)
 def do_GET(s):
  s.send(200,b'{"object":"list","data":[{"id":"strict-model-Q4_K_M.gguf"}]}' if s.path.startswith('/v1/models') else b'{"status":"ok"}')
 def do_POST(s):
  body=json.loads(s.rfile.read(int(s.headers.get('Content-Length','0'))));posts.append(body)
  if reject['on'] and 'chat_template_kwargs' in body:s.send(400,b'{"error":"Unrecognized request argument: chat_template_kwargs"}');return
  s.send(200,json.dumps({'choices':[{'message':{'role':'assistant','content':'Mock summary. 1.00'}}]}).encode())
 def log_message(s,*a):pass
class Server(socketserver.TCPServer):allow_reuse_address=True
with Server(('127.0.0.1',18776),Mock) as mock,tempfile.TemporaryDirectory() as d:
 threading.Thread(target=mock.serve_forever,daemon=True).start()
 proc=subprocess.Popen([str(root/'quillpenny-server'),str(root),str(pathlib.Path(d)/'t.db'),'18777'],stdout=subprocess.PIPE,stderr=subprocess.PIPE,text=True)
 try:
  token=proc.stdout.readline().split('token=')[1].strip()
  def call(path,data=None):
   body=json.dumps(data).encode() if data is not None else None
   req=urllib.request.Request('http://127.0.0.1:18777'+path,data=body,headers={'X-Quillpenny-Token':token,'Content-Type':'application/json'},method='POST' if body is not None else 'GET')
   return json.load(urllib.request.urlopen(req,timeout=15))
  def job():
   for _ in range(60):
    r=call('/api/ai/job')
    if r['state']=='complete':return r
    assert r['state']=='running',r;time.sleep(.1)
   raise AssertionError('job timeout')
  def settings(scale):return call('/api/ai/settings',{'host':'127.0.0.1','port':'18776','context':'8192','token_scale':str(scale)})['ok']
  assert settings(1)
  call('/api/transactions',{'date':'2026-11-06','description':'Food','type':'expense','category':'Food','amount':'10.00','notes':''})
  # 1) strict server: first try has the field and is rejected, the retry has none and works; later jobs skip the field
  assert call('/api/ai/generate',{})['state']=='running';job()
  assert len(posts)==2 and 'chat_template_kwargs' in posts[0] and 'chat_template_kwargs' not in posts[1],[list(p) for p in posts]
  base=posts[1]['max_tokens']
  assert call('/api/ai/generate',{})['state']=='running';job()
  assert len(posts)==3 and 'chat_template_kwargs' not in posts[2],'rejection must be remembered'
  # 2) a server that accepts the field keeps getting it; answer length multiplies max_tokens
  posts.clear();reject['on']=False
  assert settings(2)  # saving settings resets the remembered choice
  assert call('/api/ai/generate',{})['state']=='running';job()
  assert len(posts)==1 and 'chat_template_kwargs' in posts[0] and posts[0]['max_tokens']==base*2,(posts[0].get('max_tokens'),base)
  assert call('/api/ai/settings')['token_scale']==2
  assert call('/api/ai/settings',{'host':'127.0.0.1','port':'18776','context':'8192','token_scale':'3'}).get('ok') is False
  print('PASS: AI compatibility')
 finally:
  proc.terminate()
