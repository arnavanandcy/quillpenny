"""Shared helper for the newer tests: a real server on its own port, database and data folder."""
import base64,http.client,json,os,pathlib,re,shutil,subprocess,tempfile,time
root=pathlib.Path(__file__).resolve().parents[1]
def binary():
 for n in ('quillpenny-server.exe','quillpenny-server'):
  if (root/n).exists() and (os.name=='nt')==n.endswith('.exe'):return str(root/n)
 return str(root/'quillpenny-server')
class Server:
 def __init__(self,port,env=None):
  self.port=port;self.tmp=tempfile.TemporaryDirectory(ignore_cleanup_errors=True);self.dir=pathlib.Path(self.tmp.name);self.env={**os.environ,**(env or {})}
  shutil.copytree(root/'web',self.dir/'web')
  for n in ('data','logs'):(self.dir/n).mkdir()
  self.db=self.dir/'data'/'ledger.db'
 def start(self):
  self.err=open(self.dir/'stderr.txt','a')
  self.p=subprocess.Popen([binary(),str(self.dir),str(self.db),str(self.port)],stdout=subprocess.PIPE,stderr=self.err,text=True,env=self.env,cwd=self.dir)
  line=self.p.stdout.readline();m=re.search(r'token=([0-9a-f]+)',line);assert m,(line,(self.dir/'stderr.txt').read_text());self.token=m.group(1);return self
 def stop(self):
  self.p.terminate();self.p.wait(10);self.err.close()
 def __enter__(self):return self.start()
 def __exit__(self,*a):
  self.stop();self.tmp.cleanup()
 def raw(self,method,path,body=None):
  c=http.client.HTTPConnection('127.0.0.1',self.port,timeout=60)
  c.request(method,path,body=json.dumps(body) if body is not None else None,headers={'Content-Type':'application/json','X-Quillpenny-Token':self.token})
  r=c.getresponse();d=r.read();c.close();return r,d
 def get(self,path):return json.loads(self.raw('GET',path)[1])
 def post(self,path,body):return json.loads(self.raw('POST',path,body)[1])
 def job(self,filename,data=None,text=None,**kw):
  """Imports a file and waits. Returns the finished job."""
  b={'filename':filename,'use_ai':False,**kw}
  if text is not None:b.update(file_type='txt',text=text)
  else:b.update(file_type=b.get('file_type','pdf'),base64=base64.b64encode(data).decode())
  r=self.post('/api/job/start',b);assert r.get('ok'),r
  for _ in range(1200):
   j=next(x for x in self.get('/api/job/list')['jobs'] if x['id']==r['job_id'])
   if not j['active']:return j
   time.sleep(.05)
  raise AssertionError('import did not finish')
