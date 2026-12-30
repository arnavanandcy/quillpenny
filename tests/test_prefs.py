"""Preferences API: defaults, validation, persistence across restart, profile currency follows."""
import http.client,json,pathlib,re,subprocess,tempfile
root=pathlib.Path(__file__).resolve().parents[1]
PORT=18795
def start(db):
 p=subprocess.Popen([str(root/'quillpenny-server'),str(root),db,str(PORT)],stdout=subprocess.PIPE,stderr=subprocess.PIPE,text=True)
 line=p.stdout.readline();m=re.search(r'token=([0-9a-f]+)',line);assert m,line;return p,m.group(1)
def req(t,method,path,body=None):
 c=http.client.HTTPConnection('127.0.0.1',PORT,timeout=10)
 c.request(method,path,body=json.dumps(body) if body is not None else None,headers={'Content-Type':'application/json','X-Quillpenny-Token':t})
 r=c.getresponse();d=r.read();c.close();return r.status,json.loads(d)
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
 db=str(pathlib.Path(d)/'t.db')
 p,t=start(db)
 try:
  s,j=req(t,'GET','/api/prefs')
  assert j.pop('ocr') in (True,False) and 'JPY' in j.pop('currencies')
  assert s==200 and j=={'currency':'INR','locale':'en-IN','language':'en','theme':'dark','date_order':'auto','setup_done':'0'},j
  req(t,'POST','/api/profile',{'nickname':'Asha'})
  s,j=req(t,'POST','/api/prefs',{'currency':'USD','locale':'en-US','date_order':'mdy','theme':'light'})
  assert s==200 and j['currency']=='USD' and j['locale']=='en-US' and j['date_order']=='mdy' and j['theme']=='light',j
  assert req(t,'GET','/api/profile')[1]['currency']=='USD'
  for bad in ({'currency':'XXX'},{'currency':'usd'},{'language':'xx'},{'theme':'blue'},{'date_order':'ymd'},{'locale':'en_US'},{'locale':'x'*20},{'setup_done':'2'}):
   s,j=req(t,'POST','/api/prefs',bad);assert j.get('error'),bad
  assert req(t,'GET','/api/prefs')[1]['currency']=='USD'  # bad request changed nothing
  # a bad field in a multi-field request saves none of them
  req(t,'POST','/api/prefs',{'language':'hi','theme':'blue'})
  assert req(t,'GET','/api/prefs')[1]['language']=='en'
 finally:
  p.terminate();p.wait(10)
 p,t=start(db)
 try:
  assert req(t,'GET','/api/prefs')[1]['currency']=='USD'
 finally:
  p.terminate();p.wait(10)
print('prefs ok')
