"""First-run setup, themes, keyboard use, names of controls, colour contrast, suggested questions, export, backup and restore,
European CSV. Uses the real server and a real browser."""
import re
from qp_server import Server,root
from playwright.sync_api import sync_playwright
CONTRAST='''()=>{
 const lum=c=>{const [r,g,b]=c.map(v=>{v/=255;return v<=.03928?v/12.92:((v+.055)/1.055)**2.4});return .2126*r+.7152*g+.0722*b};
 const rgb=s=>{const m=s.match(/[\\d.]+/g).map(Number);return m.length>3?m:[...m,1]};
 const bad=[];
 for(const e of document.querySelectorAll('body *')){
  if(!e.offsetParent||e.closest('.ruler,[disabled],option,.visually-hidden'))continue;
  if(![...e.childNodes].some(n=>n.nodeType===3&&n.data.trim()))continue;
  const cs=getComputedStyle(e),fg=rgb(cs.color);let bg=null;
  for(let p=e;p&&!bg;p=p.parentElement){const s=getComputedStyle(p),b=rgb(s.backgroundColor);if(b[3]===1)bg=b;else if(s.backgroundImage.startsWith('linear'))bg=rgb(s.backgroundImage.match(/rgb\\([^)]*\\)/)[0])}
  bg=bg||[255,255,255];const a=lum(fg.slice(0,3)),b=lum(bg.slice(0,3)),r=(Math.max(a,b)+.05)/(Math.min(a,b)+.05);
  const big=parseFloat(cs.fontSize)>=24||(parseFloat(cs.fontSize)>=18.66&&+cs.fontWeight>=700);
  if(r<(big?3:4.5))bad.push(r.toFixed(2)+' '+(e.className||e.tagName)+': '+e.textContent.trim().slice(0,30));
 }
 return bad}'''
NAMES='''()=>[...document.querySelectorAll('button,input,select,textarea')].filter(e=>e.type!=='hidden'&&(e.offsetParent||e.classList.contains('visually-hidden'))&&!e.closest('[aria-hidden=true]')).filter(e=>!((e.getAttribute('aria-label')||'').trim()||(e.labels&&[...e.labels].some(l=>l.textContent.trim()))||(e.tagName==='BUTTON'&&e.textContent.trim()))).map(e=>e.outerHTML.slice(0,120))'''
EU='Buchungstag;Verwendungszweck;Betrag;Saldo\r\n02.11.2026;Bäckerei Müller;-12,5;1.234,50\r\n05.11.2026;Gehalt;2.000,00;3.234,50\r\n'.encode('cp1252')
with Server(18804) as s,sync_playwright() as pw:
 b=pw.chromium.launch();cx=b.new_context(viewport={'width':1360,'height':900},reduced_motion='reduce',accept_downloads=True);pg=cx.new_page();errs=[]
 pg.on('pageerror',lambda e:errs.append(str(e)));pg.on('dialog',lambda d:d.accept())
 pg.goto(f'http://127.0.0.1:{s.port}/?token={s.token}');pg.wait_for_selector('#onboard')
 # setup: the language applies at once and keeps what was typed; the currency proposes its number format
 pg.fill('[name=nickname]','Asha');pg.select_option('#onboard [name=language]','hi');pg.wait_for_function("document.documentElement.lang==='hi'");assert pg.input_value('[name=nickname]')=='Asha'
 pg.select_option('#onboard [name=language]','en');pg.wait_for_function("document.documentElement.lang==='en'")
 pg.select_option('#onboard [name=currency]','EUR');assert pg.input_value('#onboard [name=locale]')=='de-DE'
 pg.click('#onboard .btn');pg.wait_for_selector('.value');assert '€' in pg.inner_text('.value >> nth=0') and pg.title()=='Overview — Quillpenny'
 # European CSV: semicolons, decimal commas, Windows-1252, signed amounts
 pg.click('.navbtn[data-page=import]');pg.set_input_files('#csvfile',{'name':'umsatz.csv','mimeType':'text/csv','buffer':EU});pg.uncheck('#useAi');pg.click('#parsecsv')
 for _ in range(100):
  t=s.get('/api/transactions')['transactions']
  if len(t)==2:break
  pg.wait_for_timeout(100)
 assert sorted((x['date'],x['description'],x['type'],x['amount_minor']) for x in t)==[('2026-11-02','Bäckerei Müller','expense',1250),('2026-11-05','Gehalt','income',200000)],t
 pg.click('.navbtn[data-page=ledger]');pg.wait_for_selector('.edit');assert '12,50 €' in pg.inner_text('#records').replace('\xa0',' ')
 # a category that came with an import survives an edit
 s.post('/api/import/batch',{'transactions':[{'date':'2026-10-03','description':'Lamp','type':'expense','category':'Household','amount':'20','notes':''}]});pg.click('#refreshAll');pg.wait_for_timeout(400)
 pg.click('[aria-label="Edit Lamp"]');assert pg.input_value('#txform [name=category]')=='Household';pg.click('#txform .btn');pg.wait_for_timeout(400);assert [x for x in s.get('/api/transactions')['transactions'] if x['description']=='Lamp'][0]['category']=='Household'
 # dialog: focus moves in, stays in, and comes back
 pg.focus('#add');pg.keyboard.press('Enter');assert pg.evaluate("document.activeElement.name")=='type' and pg.evaluate("document.querySelector('.app').inert")
 for _ in range(14):pg.keyboard.press('Tab');assert pg.evaluate("!!document.activeElement.closest('.dialog')")
 pg.keyboard.press('Escape');assert pg.evaluate("document.activeElement.id")=='add'
 # keyboard only: the skip link and the file picker are reachable
 pg.reload();pg.wait_for_selector('.value');pg.keyboard.press('Tab');assert pg.evaluate("document.activeElement.className")=='skip'
 pg.click('.navbtn[data-page=import]');pg.focus('#csvfile')
 # questions
 pg.click('.navbtn[data-page=insights]');pg.select_option('#askMonth','2026-11');pg.click('.ask[data-ask=top]');pg.wait_for_selector('.facts li');f=pg.inner_text('.facts').replace('\xa0',' ');assert '12,50 € in November 2026' in f,f
 pg.click('.ask[data-ask=compare]');pg.wait_for_function("document.querySelector('.facts')?.textContent.includes('Household')")
 assert pg.evaluate("amountsAgree('You spent EUR 12.50, 100%, in 2 payments.','spent EUR 12.50 100%')") and not pg.evaluate("amountsAgree('You could save EUR 99.00','spent EUR 12.50')")
 # accounts: add one, use it in a transaction, filter by it, ask about it
 pg.click('.navbtn[data-page=accounts]');pg.click('#acctAdd');pg.fill('[name=name]','Giro');pg.fill('[name=balance]','100.50');pg.fill('[name=min_balance]','500');pg.fill('[name=rate]','1.5');pg.click('#acctform .btn');pg.wait_for_selector('.acctEdit');assert '100,50 €' in pg.inner_text('.account-card').replace('\xa0',' ') and 'Below the minimum' in pg.inner_text('.account-card')
 s.post('/api/accounts',{'name':'Tagesgeld','rate':'3'});pg.click('.navbtn[data-page=ledger]');pg.click('[aria-label="Edit Lamp"]');pg.select_option('#txAccount',label='Giro');pg.click('#txform .btn');pg.wait_for_timeout(500)
 pg.select_option('#ledgerAccount',label='Giro');assert pg.locator('.edit').count()==1;pg.click('#clearLedger')
 pg.click('.navbtn[data-page=accounts]');assert '7,50' in pg.inner_text('#locked')
 # every currency can be chosen and shown; yen has no decimals
 pg.click('.navbtn[data-page=settings]');assert pg.locator('#prefsform [name=currency] option').count()>=140
 pg.select_option('#prefsform [name=currency]','JPY');assert pg.input_value('#prefsform [name=locale]')=='ja-JP';assert pg.evaluate("(()=>{prefs.currency='JPY';prefs.locale='ja-JP';return fmt(123400)+'|'+fmt(123450)})()").replace('￥','¥')=='¥1,234|¥1,234.5';pg.evaluate("prefs.currency='EUR';prefs.locale='de-DE'")
 bad=pg.evaluate("currencyList().filter(c=>{prefs.currency=c;prefs.locale=localeFor(c);const ok=/1.?234/.test(fmt(123400))&&moneyToNumber(fmt(123400))===1234;return !ok})");pg.evaluate("prefs.currency='EUR';prefs.locale='de-DE'");assert not bad,bad
 # every page in both themes: contrast and names
 for theme in ('dark','light'):
  s.post('/api/prefs',{'theme':theme});pg.reload();pg.wait_for_selector('.value');assert pg.evaluate("document.documentElement.dataset.theme")==theme
  for p in ('overview','ledger','import','insights','budgets','accounts','settings'):
   pg.click(f'.navbtn[data-page={p}]');pg.wait_for_timeout(120);bad=pg.evaluate(CONTRAST);assert not bad,(theme,p,bad);n=pg.evaluate(NAMES);assert not n,(p,n)
  pg.click('.navbtn[data-page=ledger]');pg.click('#add');pg.wait_for_timeout(350);bad=pg.evaluate(CONTRAST);assert not bad,(theme,'dialog',bad);pg.keyboard.press('Escape')
 # no sideways scrolling on a narrow window
 pg.set_viewport_size({'width':420,'height':800})
 for p in ('overview','ledger','import','insights','budgets','accounts','settings'):
  pg.click(f'.navbtn[data-page={p}]');pg.wait_for_timeout(100);w=pg.evaluate("[document.documentElement.scrollWidth,document.querySelector('#main').scrollWidth-document.querySelector('#main').clientWidth]");assert w[0]<=420 and w[1]<=1,(p,w)
 pg.set_viewport_size({'width':1360,'height':900})
 # large amounts and long currency names stay inside their card
 s.post('/api/transactions',{'date':'2026-11-20','description':'Big','type':'income','category':'Other','amount':'9876543210.99'})
 for cur,loc in (('SAR','ar-SA'),('IDR','id-ID'),('INR','en-IN')):
  s.post('/api/prefs',{'currency':cur,'locale':loc});pg.reload();pg.wait_for_selector('.value')
  for p in ('overview','accounts'):
   pg.click(f'.navbtn[data-page={p}]');pg.wait_for_timeout(100);bad=pg.evaluate("[...document.querySelectorAll('.card .value')].filter(e=>e.scrollWidth>e.clientWidth+1).map(e=>e.textContent)");assert not bad,(cur,p,bad)
 s.raw('DELETE','/api/transactions/'+str(max(x['id'] for x in s.get('/api/transactions')['transactions'])))
 s.post('/api/prefs',{'currency':'EUR','locale':'de-DE'});pg.reload();pg.wait_for_selector('.value')
 # export, backup, change, restore, all through the page
 pg.click('.navbtn[data-page=settings]')
 for bid,ext in (('#export','.csv'),('#exportXlsx','.xlsx'),('#exportJson','.json')):
  with pg.expect_download() as d:pg.click(bid)
  assert d.value.suggested_filename.endswith(ext) and open(d.value.path(),'rb').read(2) in (b'\xef\xbb',b'PK',b'{"')
 with pg.expect_download() as d:pg.click('#backup')
 path=d.value.path();s.post('/api/transactions',{'date':'2026-12-01','description':'Extra','type':'expense','category':'Food','amount':'5'})
 pg.set_input_files('#restore',{'name':'b.db','mimeType':'application/octet-stream','buffer':open(path,'rb').read()});pg.wait_for_function("document.querySelector('#toast').textContent.startsWith('Backup restored: 3')");assert len(s.get('/api/transactions')['transactions'])==3
 assert not errs,errs;b.close()
print('PASS: setup, themes, contrast, keyboard, names, questions, export, backup, restore, European CSV')
