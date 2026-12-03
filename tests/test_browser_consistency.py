import json, pathlib, subprocess, tempfile, urllib.request
from playwright.sync_api import sync_playwright
root=pathlib.Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as d:
 p=subprocess.Popen([str(root/'quillpenny-server'),str(root),str(pathlib.Path(d)/'db.sqlite'),'18770'],stdout=subprocess.PIPE,stderr=subprocess.PIPE,text=True)
 try:
  token=p.stdout.readline().split('token=')[1].strip()
  def req(path,method='GET',data=None):
   q=urllib.request.Request('http://127.0.0.1:18770'+path,method=method,data=json.dumps(data).encode() if data is not None else None,headers={'X-Quillpenny-Token':token,'Content-Type':'application/json'})
   with urllib.request.urlopen(q,timeout=5) as r:return json.load(r)
  req('/api/profile','POST',{'nickname':'Test'})
  req('/api/budgets','POST',{'month':'2026-11','category':'Bills','amount':'10000.00'})
  req('/api/import/batch','POST',{'records':[{'date':'2026-11-20','description':'Future CSV','type':'expense','category':'Food','amount':'200.00'}]})
  req('/api/transactions','POST',{'date':'2026-11-06','description':'Manual electricity bill','type':'expense','category':'Bills','amount':'8000.00'})
  with sync_playwright() as pw:
   browser=pw.chromium.launch(executable_path='/usr/bin/chromium',headless=True,args=['--no-sandbox'])
   page=browser.new_page(viewport={'width':1440,'height':900})
   errs=[];page.on('pageerror',lambda e:errs.append(str(e)))
   page.goto('http://127.0.0.1:18770/?token='+token)
   page.locator('.navbtn[data-page="overview"]').wait_for()
   page.get_by_text('Recently recorded activity').wait_for()
   recent=page.locator('#recent').inner_text()
   assert recent.index('Manual electricity bill')<recent.index('Future CSV'),recent
   assert 'Manually recorded' in recent
   page.wait_for_function("document.querySelector('#summary').innerText.includes('₹8,200.00')",timeout=5000)
   assert 'Bills' in page.locator('#distribution').inner_text()
   assert 'Nov 2026' in page.locator('#timeline').inner_text()
   page.locator('.navbtn[data-page="budgets"]').click()
   page.wait_for_function("document.querySelector('#limits').innerText.includes('₹8,000.00')",timeout=5000)
   page.locator('.navbtn[data-page="ledger"]').click()
   assert 'Manual' in page.locator('#records').inner_text()
   assert not errs,errs
   page.screenshot(path=str(root/'docs/V6_1_BROWSER_VERIFICATION.png'))
   browser.close()
  print('PASS: browser recent order, manual source, totals, category, timeline, budget and ledger; no JS errors')
 finally:p.terminate();p.wait(timeout=3)
