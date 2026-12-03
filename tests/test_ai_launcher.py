"""Linux/macOS local model launcher: Start offline AI runs tools/start_ai.sh, the fake llama-server becomes ready,
the chip data shows the model, and quitting stops the model. Uses a fake llama-server; no real model."""
import json,os,pathlib,shutil,subprocess,tempfile,time,urllib.request,sys
root=pathlib.Path(__file__).resolve().parents[1]
if sys.platform=='win32':
    print('SKIP: POSIX only');sys.exit(0)
FAKE='''#!/usr/bin/env python3
import http.server,json,sys
a=sys.argv;port=int(a[a.index('--port')+1])
class H(http.server.BaseHTTPRequestHandler):
 def do_GET(s):
  d=b'{"object":"list","data":[{"id":"fake-7b-Q4_K_M.gguf"}]}' if s.path.startswith('/v1/models') else b'{"status":"ok"}'
  s.send_response(200);s.send_header('Content-Length',str(len(d)));s.end_headers();s.wfile.write(d)
 def log_message(s,*x):pass
http.server.HTTPServer(('127.0.0.1',port),H).serve_forever()
'''
with tempfile.TemporaryDirectory() as d:
    d=pathlib.Path(d);(d/'tools').mkdir();(d/'models').mkdir();(d/'runtime').mkdir();(d/'logs').mkdir();(d/'data').mkdir()
    shutil.copy(root/'tools/start_ai.sh',d/'tools/start_ai.sh')
    (d/'models/fake-7b-Q4_K_M.gguf').write_bytes(b'GGUF')
    srv=d/'runtime/llama-server';srv.write_text(FAKE);srv.chmod(0o755)
    proc=subprocess.Popen([str(root/'quillpenny-server'),str(d),str(d/'data/t.db'),'18781'],stdout=subprocess.PIPE,stderr=subprocess.PIPE,text=True)
    try:
        token=proc.stdout.readline().split('token=')[1].strip()
        def call(path,data=None):
            body=json.dumps(data).encode() if data is not None else None
            req=urllib.request.Request('http://127.0.0.1:18781'+path,data=body,headers={'X-Quillpenny-Token':token,'Content-Type':'application/json'},method='POST' if body is not None else 'GET')
            return json.load(urllib.request.urlopen(req,timeout=15))
        # port 18782 for the fake model so it never clashes with a real one on 8766
        call('/api/ai/settings',{'host':'127.0.0.1','port':'18782','context':'4096','token_scale':'1'})
        st=call('/api/ai/status');assert st['state']=='unavailable' and 'off' in st['message'].lower(),st
        assert call('/api/ai/start',{})['ok']
        for _ in range(40):
            st=call('/api/ai/status')
            if st['state']=='ready':break
            time.sleep(.5)
        assert st['state']=='ready' and st['model']=='fake-7b-Q4_K_M.gguf',st
        pid=int((d/'logs/llama.pid').read_text());os.kill(pid,0)  # running
        # ping once so the lifecycle watchdog is armed, then quit: the model must be stopped
        call('/api/ping',{});call('/api/quit',{});proc.wait(timeout=30)
        for _ in range(20):
            try:os.kill(pid,0);time.sleep(.25)
            except ProcessLookupError:break
        else:raise AssertionError('model server still running after quit')
        print('PASS: AI launcher')
    finally:
        proc.terminate()
        try:os.kill(int((d/'logs/llama.pid').read_text()),15)
        except Exception:pass
