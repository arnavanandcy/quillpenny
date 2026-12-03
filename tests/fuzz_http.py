"""Sends malformed and hostile HTTP requests to a running build (best used with the sanitizer build) and checks the server survives."""
import http.client,json,pathlib,random,re,socket,subprocess,tempfile
root=pathlib.Path(__file__).resolve().parents[1];PORT=18792
random.seed(7)
with tempfile.TemporaryDirectory() as d:
 p=subprocess.Popen([str(root/'quillpenny-server'),str(root),d+'/t.db',str(PORT)],stdout=subprocess.PIPE,stderr=subprocess.PIPE,text=True)
 try:
  tok=re.search(r'token=([0-9a-f]+)',p.stdout.readline()).group(1)
  def raw(data,read=True):
   if p.poll() is not None:raise SystemExit('server died before this request: %r\n%s'%(data[:120],p.stderr.read()[:3000]))
   s=socket.create_connection(('127.0.0.1',PORT),timeout=0.7)
   try:
    s.sendall(data)
    if read:
     try:s.recv(4096)
     except Exception:pass
   except Exception:pass
   finally:s.close()
  H='Host: 127.0.0.1:%d\r\nX-Quillpenny-Token: %s\r\n'%(PORT,tok)
  junk=[b'',b'\r\n\r\n',b'GET',b'GET / HTTP/1.1',b'\x00\xff'*100,b'GET /'+b'A'*70000+b' HTTP/1.1\r\n\r\n',
   b'POST /api/transactions HTTP/1.1\r\n'+H.encode()+b'Content-Length: -5\r\n\r\n',
   b'POST /api/transactions HTTP/1.1\r\n'+H.encode()+b'Content-Length: 99999999999\r\n\r\n',
   b'POST /api/transactions HTTP/1.1\r\n'+H.encode()+b'Content-Length: 50\r\n\r\n{"a"',
   b'GET /../../etc/passwd HTTP/1.1\r\nHost: 127.0.0.1:%d\r\n\r\n'%PORT,b'GET /%2e%2e/%2e%2e/etc/passwd HTTP/1.1\r\nHost: 127.0.0.1:'+str(PORT).encode()+b'\r\n\r\n',
   b'GET /api/transactions HTTP/1.1\r\n'+b'X-A: '+b'b'*100000+b'\r\n\r\n',
   b'GET /api/transactions HTTP/1.1\r\nHost: 127.0.0.1:%d\r\nX-Quillpenny-Token:\r\n\r\n'%PORT,
   b'GET /api/transactions HTTP/1.1\r\nHost:\r\nX-Quillpenny-Token: x\r\n\r\n',b'POST /api/ai/settings HTTP/1.1\r\n'+H.encode()+b'Content-Length: 4\r\n\r\n\\u00']
  for j in junk:raw(j)
  bodies=['{','}','[]','null','{"description":"'+'x'*70000+'"}','{"amount":"1e999"}','{"date":"2026-13-45"}','{"id":-1}','{"host":"'+'9'*500+'"}','{"text":"\\ud83d"}','\x00',
   '{"a":"\\u"}','{"records":[{"amount":"1"}'+',{"amount":"1"}'*2000+']}']
  routes=['/api/transactions','/api/budgets','/api/rules','/api/profile','/api/import/batch','/api/import/resolve','/api/import/bulk','/api/job/start','/api/pdf/extract','/api/ai/settings','/api/ai/extract','/api/ai/generate','/api/import/suggest','/api/import/undo','/api/gpay/import']
  for _ in range(150):
   r=random.choice(routes);b=random.choice(bodies).encode('utf-8','replace')
   m=random.choice(['POST','POST','GET','PUT','DELETE'])
   raw((f'{m} {r} HTTP/1.1\r\n'+H+f'Content-Type: application/json\r\nContent-Length: {len(b)}\r\n\r\n').encode()+b)
  for _ in range(40):raw(bytes(random.getrandbits(8) for _ in range(random.randint(1,600))))
  c=http.client.HTTPConnection('127.0.0.1',PORT,timeout=10);c.request('GET','/api/health');r=c.getresponse();assert r.status==200,r.status
  assert p.poll() is None,'server died'
  print('PASS: HTTP fuzz')
 finally:p.terminate();err=p.stderr.read() if p.poll() is not None else '';assert 'Sanitizer' not in err and 'runtime error' not in err,err[:2000]
