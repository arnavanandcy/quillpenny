"""Browser test: Settings -> AI server -> Test connection runs the model self-test and judges good, wrong and unusable answers."""
import http.server,json,pathlib,socketserver,subprocess,tempfile,threading,urllib.request
from playwright.sync_api import sync_playwright
root=pathlib.Path(__file__).resolve().parents[1]
mode={'v':'good'}
ANS={'good':'[{"date":"2026-11-05","description":"Coffee","type":"expense","amount":"89.50","category":"Food"}]',
     'wrong':'[{"date":"2026-11-05","description":"Coffee","type":"expense","amount":"98.00","category":"Food"}]',
     'prose':'Sure! Here is the transaction you asked about: coffee.'}
class M(http.server.BaseHTTPRequestHandler):
 def send(s,d):
  s.send_response(200);s.send_header('Content-Length',str(len(d)));s.end_headers();s.wfile.write(d)
 def do_GET(s):s.send(b'{"object":"list","data":[{"id":"test-model-Q4_K_M.gguf"}]}' if s.path.startswith('/v1/models') else b'{"status":"ok"}')
 def do_POST(s):
  s.rfile.read(int(s.headers.get('Content-Length','0')))
  s.send(json.dumps({'choices':[{'message':{'content':ANS[mode['v']]}}]}).encode())
 def log_message(s,*a):pass
class S(socketserver.TCPServer):allow_reuse_address=True
with S(('127.0.0.1',18783),M) as m,tempfile.TemporaryDirectory() as d:
 threading.Thread(target=m.serve_forever,daemon=True).start()
 p=subprocess.Popen([str(root/'quillpenny-server'),str(root),d+'/t.db','18784'],stdout=subprocess.PIPE,text=True)
 try:
  tok=p.stdout.readline().split('token=')[1].strip()
  def post(path,data):urllib.request.urlopen(urllib.request.Request('http://127.0.0.1:18784'+path,data=json.dumps(data).encode(),method='POST',headers={'X-Quillpenny-Token':tok,'Content-Type':'application/json'}))
  post('/api/profile',{'nickname':'Demo'});post('/api/ai/settings',{'host':'127.0.0.1','port':'18783','context':'8192','token_scale':'1'})
  with sync_playwright() as pw:
   b=pw.chromium.launch(executable_path='/usr/bin/chromium',args=['--no-sandbox']);pg=b.new_page(viewport={'width':1400,'height':1000})
   pg.goto('http://127.0.0.1:18784/?token='+tok);pg.keyboard.press('Escape');pg.wait_for_timeout(1200)
   pg.locator('.navbtn[data-page="settings"]').click();pg.wait_for_selector('#aiTest')
   for key,expect in (('good','Self-test passed'),('wrong','got the date or amount wrong'),('prose','required JSON format')):
    mode['v']=key;pg.click('#aiTest')
    pg.wait_for_function("t=>document.querySelector('#aiSetMsg').innerText.includes(t)",arg=expect,timeout=20000)
    txt=pg.inner_text('#aiSetMsg');assert 'test model' in txt.lower() or 'Model:' in txt,txt
   mode['v']='good';pg.click('#aiSelf');pg.wait_for_function("document.querySelector('#aiSetMsg').innerText.includes('Self-test passed')",timeout=20000)
   b.close()
  print('PASS: AI self-test (browser)')
 finally:p.terminate()
