"""Security checks: random 256-bit token, token on every API call (GET too), exact token match, Host and Origin checks,
and string-aware JSON field reading (a value can never be mistaken for a key)."""
import http.client,json,pathlib,re,subprocess,tempfile
root=pathlib.Path(__file__).resolve().parents[1]
PORT=18791
def start(d):
 p=subprocess.Popen([str(root/'quillpenny-server'),str(root),str(pathlib.Path(d)/'t.db'),str(PORT)],stdout=subprocess.PIPE,stderr=subprocess.PIPE,text=True)
 line=p.stdout.readline();m=re.search(r'token=([0-9a-f]+)',line);assert m,line;return p,m.group(1)
def req(method,path,body=None,headers=None):
 c=http.client.HTTPConnection('127.0.0.1',PORT,timeout=10)
 h={'Content-Type':'application/json'};h.update(headers or {})
 c.request(method,path,body=json.dumps(body) if body is not None else None,headers=h)
 r=c.getresponse();data=r.read();c.close()
 try:return r.status,json.loads(data)
 except Exception:return r.status,data
with tempfile.TemporaryDirectory() as d1,tempfile.TemporaryDirectory() as d2:
 p1,t1=start(d1)
 try:
  assert re.fullmatch(r'[0-9a-f]{64}',t1),t1
  T={'X-Quillpenny-Token':t1}
  # token required for GET as well as POST; health stays open
  assert req('GET','/api/health')[0]==200
  assert req('GET','/api/transactions')[0]==403
  assert req('GET','/api/transactions',headers=T)[0]==200
  assert req('POST','/api/profile',{'nickname':'A'})[0]==403
  # exact match only: prefix, extension, empty, other case
  for bad in (t1[:-1],t1+'0',t1[:32],'',t1.upper()):
   assert req('GET','/api/transactions',headers={'X-Quillpenny-Token':bad})[0]==403,bad
  # header names are case-insensitive
  assert req('GET','/api/transactions',headers={'x-quillpenny-token':t1})[0]==200
  # Host (DNS rebinding) and Origin
  assert req('GET','/api/transactions',headers={**T,'Host':'evil.example:%d'%PORT})[0]==403
  assert req('GET','/',headers={'Host':'evil.example:%d'%PORT})[0]==403
  assert req('GET','/api/transactions',headers={**T,'Host':'localhost:%d'%PORT})[0]==200
  assert req('GET','/api/transactions',headers={**T,'Origin':'http://evil.example'})[0]==403
  assert req('GET','/api/transactions',headers={**T,'Origin':'http://127.0.0.1:9999'})[0]==403
  assert req('GET','/api/transactions',headers={**T,'Origin':'http://127.0.0.1:%d'%PORT})[0]==200
  assert req('GET','/api/transactions',headers={**T,'Origin':'http://127.0.0.1:%d.evil.example'%PORT})[0]==403
  # a token placed in the body or in a different header does not count
  assert req('POST','/api/profile',{'nickname':'A','X-Quillpenny-Token':t1})[0]==403
  # JSON field reading: key names inside values, escapes, unicode
  req('POST','/api/profile',{'nickname':'Tester'},T)
  body={'notes':'amount','description':'Lunch "amount": 1 \\ ok\tcafé \U0001F600','type':'expense','category':'Food','date':'2026-11-06','amount':'5.00'}
  s,r=req('POST','/api/transactions',body,T);assert s==200 and r.get('ok'),(s,r)
  s,r=req('GET','/api/transactions',headers=T);tx=r['transactions'][0]
  assert tx['amount_minor']==500,tx
  assert tx['description']==body['description'],(tx['description'],body['description'])
  raw=json.dumps(body,ensure_ascii=True)  # \u escapes and a surrogate pair on the wire
  assert '\\ud83d' in raw.lower()
  s,r=req('POST','/api/transactions',body,T)
  c=http.client.HTTPConnection('127.0.0.1',PORT,timeout=10);c.request('POST','/api/transactions',body=raw,headers={**T,'Content-Type':'application/json'});rr=c.getresponse();assert json.loads(rr.read()).get('ok');c.close()
  s,r=req('GET','/api/transactions',headers=T);assert all(x['description']==body['description'] for x in r['transactions']),[x['description'] for x in r['transactions']]
 finally:p1.terminate();p1.wait(10)
 p2,t2=start(d2)
 try:assert t2!=t1,'tokens must differ between launches'
 finally:p2.terminate();p2.wait(10)
print('PASS: security')
