import pathlib,subprocess,tempfile,time,urllib.request,json
from playwright.sync_api import sync_playwright
root=pathlib.Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as d:
 p=subprocess.Popen([str(root/'quillpenny-server'),str(root),str(pathlib.Path(d)/'ledger.db'),'18781'],stdout=subprocess.PIPE,stderr=subprocess.PIPE,text=True,bufsize=1)
 try:
  line=p.stdout.readline();token=line.split('token=')[1].strip()
  def api(path,method='GET',body=None):
   r=urllib.request.Request('http://127.0.0.1:18781'+path,method=method,data=json.dumps(body).encode() if body is not None else None,headers={'X-Quillpenny-Token':token,'Content-Type':'application/json'})
   with urllib.request.urlopen(r,timeout=5) as f:return json.load(f)
  api('/api/profile','POST',{'nickname':'BrowserQA'})
  api('/api/transactions','POST',{'date':'2026-11-01','description':'Previous pharmacy purchase','type':'expense','category':'Health','amount':'11000.00'})
  api('/api/budgets','POST',{'month':'2026-11','category':'Health','amount':'1234.00'})
  with sync_playwright() as pw:
   browser=pw.chromium.launch(headless=True,executable_path='/usr/bin/chromium',args=['--no-sandbox'])
   page=browser.new_page(viewport={'width':1440,'height':900})
   errors=[];page.on('pageerror',lambda e:errors.append(str(e)))
   page.goto('http://127.0.0.1:18781/?token='+token);page.wait_for_selector('text=Hello, BrowserQA.')
   page.locator('[data-page="budgets"]').click();page.get_by_text('View contributing expenses').click()
   assert page.get_by_text('Previous pharmacy purchase').is_visible()
   assert page.get_by_text('₹11,000.00').count()>=1
   # Manual entry through actual UI, not a direct API request.
   page.locator('[data-page="overview"]').click();page.locator('#newtx').click()
   f=page.locator('#txform');f.locator('[name="type"]').select_option('expense');f.locator('[name="amount"]').fill('1234.00');f.locator('[name="date"]').fill('2026-11-06');f.locator('[name="category"]').select_option('Health');f.locator('[name="description"]').fill('Meds test');f.locator('button.btn:not(.secondary)').click()
   page.wait_for_selector('#modal.hidden',state='attached')
   page.locator('[data-page="budgets"]').click();page.get_by_text('View contributing expenses').click()
   assert page.get_by_text('Meds test').is_visible()
   page.get_by_text('₹12,234.00').first.wait_for(state='attached',timeout=5000)
   page.locator('#budgetRefresh').click();page.get_by_text('Financial data refreshed from SQLite.').wait_for()
   page.get_by_text('₹12,234.00').first.wait_for(state='attached',timeout=5000)
   # Prevent refresh from discarding open form.
   page.locator('[data-page="ledger"]').click();page.locator('#add').click();page.locator('#txform [name="description"]').fill('unsaved draft')
   page.locator('#refreshAll').dispatch_event('click');page.wait_for_timeout(800);assert page.locator('#txform [name="description"]').input_value()=='unsaved draft'
   assert not errors,errors
   browser.close()
  print('PASS: browser manual entry, old+new budget totals, breakdown, manual refresh, unsaved draft protected')
 finally:p.terminate();p.wait(timeout=5)
