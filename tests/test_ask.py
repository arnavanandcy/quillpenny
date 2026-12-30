"""The three suggested questions: numbers come from C, the model only receives finished sentences, the app works without a model."""
import http.server,json,socketserver,threading,time
from qp_server import Server
seen=[]
class Mock(http.server.BaseHTTPRequestHandler):
 def do_GET(self):self.out(b'{"status":"ok"}')
 def do_POST(self):
  b=json.loads(self.rfile.read(int(self.headers['Content-Length'])));seen.append(b);self.out(json.dumps({'choices':[{'message':{'content':'Food was INR 450.00.'}}]}).encode())
 def out(self,d):self.send_response(200);self.send_header('Content-Length',str(len(d)));self.end_headers();self.wfile.write(d)
 def log_message(self,*a):pass
class Srv(socketserver.ThreadingTCPServer):allow_reuse_address=True;daemon_threads=True
T=[('2026-08-05','Rent','expense','Bills','1000'),('2026-09-05','Cafe','expense','Food','100'),('2026-10-05','Cafe','expense','Food','200'),('2026-10-06','Rent','expense','Bills','1000'),('2026-10-01','Pay','income','Other','2000'),
   ('2026-11-01','Pay','income','Other','2500'),('2026-11-02','Cafe','expense','Food','150'),('2026-11-03','Cafe','expense','Food','150'),('2026-11-04','CAFE','expense','Food','150'),('2026-11-06','Rent','expense','Bills','1000'),('2026-11-07','To savings','transfer','Other','700')]
with Server(18799) as s:
 for d,n,t,c,a in T:assert s.post('/api/transactions',{'date':d,'description':n,'type':t,'category':c,'amount':a})['ok']
 s.post('/api/budgets',{'month':'2026-11','category':'Food','amount':'400'})
 ask=lambda q,m='2026-11',**k:s.post('/api/ask',{'question':q,'month':m,**k})
 r=ask('top');p=r['plain'];assert 'You spent INR 1450.00 in 2026-11.' in p and 'Bills is the largest category: INR 1000.00, which is 69% of your spending. Payments: 1.' in p and 'Food: INR 450.00 (31%).' in p,p
 assert r['facts'][0]=={'t':'You spent {0} in {1}.','a':[{'m':145000},{'d':'2026-11'}]} and r['explaining'] is False
 p=ask('compare')['plain'];assert 'INR 1450.00 in 2026-11 and INR 1200.00 in 2026-10' in p and 'That is INR 250.00 more (21%).' in p and 'Food went up by INR 250.00: INR 450.00 now, INR 200.00 before.' in p and 'Bills' not in p,p
 p=ask('save')['plain'];assert 'you kept INR 1050.00 of your income, which is 42%' in p and 'Food is INR 350.00 above its recent monthly average of INR 100.00' in p and 'Food is over its budget of INR 400.00 by INR 50.00' in p and '"Cafe" 3 times, INR 450.00 in total' in p and 'saves INR 45.00 a month' in p,p
 assert '700.00' not in p  # transfers are not spending
 assert 'no transactions in 2026-07' in ask('compare','2026-08')['plain']
 assert ask('compare','2026-01')['ok'] is False and ask('top','2026-13')['ok'] is False and ask('invest')['ok'] is False
 # January looks back to December of the previous year
 s.post('/api/transactions',{'date':'2027-01-02','description':'X','type':'expense','category':'Food','amount':'5'});assert '2026-12' in ask('compare','2027-01')['plain']
 # with a model: it receives the facts and only the facts
 m=Srv(('127.0.0.1',8766),Mock);threading.Thread(target=m.serve_forever,daemon=True).start()
 r=ask('top',explain=1);assert r['explaining'] is True
 for _ in range(100):
  j=s.get('/api/ai/job')
  if j['state']!='running':break
  time.sleep(.05)
 assert j['state']=='complete' and j['result']=='Food was INR 450.00.',j
 u=seen[-1]['messages'][1]['content'];assert r['plain'].strip() in u and 'To savings' not in u,u
 m.shutdown()
print('PASS: suggested questions')
