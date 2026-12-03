import json,pathlib,subprocess,tempfile,time,urllib.request
from playwright.sync_api import sync_playwright
root=pathlib.Path(__file__).resolve().parents[1];d=tempfile.mkdtemp()
p=subprocess.Popen([str(root/'quillpenny-server'),str(root),d+'/l.db','18798'],stdout=subprocess.PIPE,text=True)
try:
    tok=p.stdout.readline().split('token=')[1].strip()
    def call(path,data=None):
        r=urllib.request.Request('http://127.0.0.1:18798'+path,method='POST' if data is not None else 'GET',data=json.dumps(data).encode() if data is not None else None,headers={'X-Quillpenny-Token':tok,'Content-Type':'application/json'});return json.load(urllib.request.urlopen(r,timeout=20))
    call('/api/profile',{'nickname':'T'})
    text='Date Description Amount\n'+'\n'.join(f"{i+1:02d}/10/2026   Entry Person {i}   {i+11}.00" for i in range(6))
    j=call('/api/job/start',{'filename':'m.txt','file_type':'txt','text':text,'use_ai':False})['job_id']
    for _ in range(30):
        time.sleep(.5)
        if [x for x in call('/api/job/list')['jobs'] if x['id']==j][0]['state']=='completed':break
    with sync_playwright() as pw:
        b=pw.chromium.launch(executable_path='/usr/bin/chromium',args=['--no-sandbox']);pg=b.new_page(viewport={'width':1440,'height':900})
        errs=[];pg.on('pageerror',lambda e:errs.append(str(e)))
        pg.goto('http://127.0.0.1:18798/?token='+tok);pg.click('[data-page=import]');pg.click('#reviewGpay');pg.wait_for_selector('tr[data-gpay]')
        rows=pg.locator('tr[data-gpay]');n=rows.count();assert n>=3,n
        ids=[rows.nth(i).get_attribute('data-gpay') for i in range(n)]
        for i in range(1,n):
            pg.locator(f'tr[data-gpay="{ids[i]}"] .gpayType').select_option('income' if i%2 else 'expense')
            pg.locator(f'tr[data-gpay="{ids[i]}"] .gpayCategory').select_option('Food' if i%2 else 'Travel')
        pg.locator(f'tr[data-gpay="{ids[0]}"] .gpayApprove').click();pg.wait_for_selector(f'tr[data-gpay="{ids[0]}"]',state='detached')
        pg.wait_for_timeout(500)
        for i in range(1,n):
            tr=pg.locator(f'tr[data-gpay="{ids[i]}"]')
            assert tr.locator('.gpayType').input_value()==('income' if i%2 else 'expense'),i
            assert tr.locator('.gpayCategory').input_value()==('Food' if i%2 else 'Travel'),i
        assert not errs,errs;b.close()
    print('PASS: per-row Type/Category choices survive approving another row')
finally:p.terminate()
