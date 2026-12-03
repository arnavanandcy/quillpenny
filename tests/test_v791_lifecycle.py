import json,pathlib,subprocess,tempfile,time,urllib.request
root=pathlib.Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as d:
 p=subprocess.Popen([str(root/'quillpenny-server'),str(root),str(pathlib.Path(d)/'db'),'18791'],stdout=subprocess.PIPE,text=True)
 tok=p.stdout.readline().split('token=')[1].strip()
 def post(path):
  r=urllib.request.Request('http://127.0.0.1:18791'+path,method='POST',data=b'{}',headers={'X-Quillpenny-Token':tok,'Content-Type':'application/json'})
  return json.load(urllib.request.urlopen(r,timeout=5))
 time.sleep(3);assert p.poll() is None,'must stay up before any page connects'
 assert post('/api/ping')['ok'];time.sleep(3);assert p.poll() is None
 post('/api/bye');time.sleep(5);post('/api/ping');time.sleep(12);assert p.poll() is None,'ping after bye (reload) must cancel shutdown'
 post('/api/bye');t=time.time()
 while p.poll() is None and time.time()-t<25:time.sleep(.5)
 assert p.poll()==0,'server must exit after browser closes'
 print('PASS: ping keeps alive, reload survives, close shuts server down in %.0fs'%(time.time()-t))
