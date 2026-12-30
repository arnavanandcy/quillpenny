"""Every text the interface shows has a translation in every language. Walks through all pages, dialogs and messages and collects
anything a dictionary does not cover. Usage: test_i18n_browser.py [--list] [codes]; --list prints the gaps instead of failing."""
import json,re,sys
from qp_server import Server,root
from playwright.sync_api import sync_playwright
# Names of formats, products and values that stay as they are in every language
KEEP=re.compile(r'^(CSV|Excel|JSON|OFX|QIF|MT940|CAMT|OFX file|QIF file|MT940 file|CAMT file|FamX|Google Pay|XLSX|v?\d[\d.]*|·|127\.0\.0\.1|SWIGGY|Tech Dev|[A-Z]{3}|Giro|Zwei|page \d+)$')
TEXT='Date Description Amount\n'+'\n'.join(f'{i+1:02d}/10/2026   Entry Person {i}   {i+11}.00' for i in range(6))
def walk(lang):
 with Server(18802) as s,sync_playwright() as pw:
  b=pw.chromium.launch();pg=b.new_page(viewport={'width':1360,'height':900},reduced_motion='reduce');errs=[]
  pg.on('pageerror',lambda e:errs.append(str(e)));pg.on('dialog',lambda d:d.accept())
  pg.add_init_script('window.i18nMissing=new Set()')
  s.post('/api/prefs',{'language':lang})
  url=f'http://127.0.0.1:{s.port}/?token={s.token}';missing=set()
  def grab():pg.wait_for_timeout(120);missing.update(pg.evaluate('[...window.i18nMissing]'))
  def nav(p):pg.click(f'.navbtn[data-page={p}]');grab()
  pg.goto(url);pg.wait_for_selector('#onboard');grab();assert pg.evaluate('document.documentElement.lang')==lang
  pg.click('#demoStart');pg.wait_for_selector('.month-group');grab()
  for p in ('ledger','import','insights','budgets','accounts','settings','overview'):nav(p)
  nav('insights')
  for q in ('save','top','compare','recurring'):pg.click(f'.ask[data-ask={q}]');pg.wait_for_timeout(300);grab()
  nav('accounts');pg.click('#acctAdd');grab();pg.fill('[name=name]','Giro');pg.fill('[name=balance]','5');pg.fill('[name=min_balance]','500');pg.fill('[name=rate]','1');pg.fill('[name=fee]','2');pg.click('#acctform .btn');pg.wait_for_selector('.acctEdit');grab()
  s.post('/api/accounts',{'name':'Zwei','rate':'3'});pg.click('#refreshAll');pg.wait_for_timeout(400);grab();pg.click('.acctEdit >> nth=0');grab();pg.keyboard.press('Escape')
  nav('insights');pg.click('.ask[data-ask=recurring]');pg.wait_for_timeout(300);grab()
  facts=set()
  for t in re.findall(r'fact\(f,(?:[^"]*\?)? *"((?:[^"\\]|\\.)*)"(?: : "((?:[^"\\]|\\.)*)")?',(root/'src'/'ask.c').read_text()):facts.update(x.replace('\\"','"') for x in t if x)
  pg.click('#localreport');pg.wait_for_timeout(400);grab()
  nav('ledger');pg.click('#add');grab();pg.fill('[name=amount]','abc');pg.fill('[name=description]','x');pg.click('#txform .btn');pg.wait_for_timeout(200);grab();pg.keyboard.press('Escape')
  pg.click('.edit >> nth=0');grab();pg.click('#txform .btn');pg.wait_for_timeout(500);grab()
  pg.click('.delete >> nth=0');pg.wait_for_timeout(500);grab();pg.fill('#search','zzzz');grab()
  nav('budgets');pg.fill('#budgetform [name=amount]','5');pg.click('#budgetform .btn');pg.wait_for_timeout(500);grab();pg.click('.budget-breakdown');grab();pg.click('#budgetRefresh');pg.wait_for_timeout(400);grab()
  nav('settings');pg.click('#prefsform .btn');pg.wait_for_timeout(400);grab();pg.fill('#ruleform [name=keyword]','swig');pg.click('#ruleform .btn');pg.wait_for_timeout(400);grab();pg.click('#profileform .btn');pg.wait_for_timeout(400);grab()
  pg.set_input_files('#redactFile',{'name':'a.txt','mimeType':'text/plain','buffer':TEXT.encode()});pg.wait_for_selector('#redacted');grab();pg.click('#redactClose')
  pg.click('#exportJson');pg.wait_for_timeout(300);grab();pg.click('#backup');pg.wait_for_timeout(500);grab()
  nav('import');pg.click('#parsecsv');grab();pg.set_input_files('#csvfile',{'name':'m.txt','mimeType':'text/plain','buffer':TEXT.encode()});pg.click('#parsecsv');pg.wait_for_selector('tr[data-gpay]',timeout=15000);grab()
  pg.locator('.gpayApprove').first.click();pg.wait_for_timeout(600);grab();pg.click('#gpayApproveAll');pg.wait_for_timeout(200);grab();pg.click('#gpayHistory');pg.wait_for_selector('.histUndo');grab();nav('overview');grab()
  nav('import');pg.set_input_files('#csvfile',{'name':'p.csv','mimeType':'text/csv','buffer':b'Date,Description,Amount\n2026-11-01,Shop,5\nbad,Shop,5\n'});pg.click('#parsecsv');pg.wait_for_selector('#commit');grab()
  pg.click('.navbtn[data-page=import]');pg.set_input_files('#csvfile',{'name':'p.txt','mimeType':'text/plain','buffer':b'nothing to read in here, only words and words'});pg.uncheck('#useAi');pg.click('#parsecsv');pg.wait_for_timeout(1800);grab()
  nav('settings');pg.click('#demoRemove');pg.wait_for_timeout(500);grab()
  # user text is never translated, even when it equals an interface word
  s.post('/api/transactions',{'date':'2026-12-01','description':'Import','type':'expense','category':'Food','amount':'5'});pg.reload();pg.wait_for_selector('.month-group');nav('ledger')
  assert pg.locator('td[translate=no]',has_text='Import').count()==1
  if lang=='ar':
   pg.click('.navbtn[data-page=overview]');box=lambda q:pg.locator(q).bounding_box();assert pg.evaluate('document.documentElement.dir')=='rtl' and box('.nav')['x']>box('#main')['x']>=0
   pg.set_viewport_size({'width':420,'height':800})
   for p in ('overview','ledger','import','insights','budgets','accounts','settings'):pg.click(f'.navbtn[data-page={p}]');pg.wait_for_timeout(80);assert pg.evaluate("document.documentElement.scrollWidth")<=420,p
   pg.set_viewport_size({'width':1360,'height':900});pg.click('.navbtn[data-page=ledger]')
  # back to English without a reload: every node returns to its source text
  if '--list' not in sys.argv:
   assert pg.locator('.navbtn[data-page=ledger] b').inner_text()!='Ledger'
   pg.evaluate("savePrefs({language:'en'})");pg.wait_for_timeout(300);assert pg.locator('.navbtn[data-page=ledger] b').inner_text()=='Ledger' and pg.locator('#add').inner_text()=='+ New transaction'
  b.close()
 d=json.loads((root/'web'/'lang'/f'{lang}.json').read_text(encoding='utf-8'))
 missing={m for m in missing|{f for f in facts if f not in d} if not KEEP.match(m) and m not in d.values()}
 if '--list' in sys.argv:print(lang,json.dumps(sorted(missing),ensure_ascii=False,indent=0));return
 for k,v in d.items():
  assert sorted(re.findall(r'\{\d\}',k))==sorted(re.findall(r'\{\d\}',v)),('placeholders differ',lang,k,v)
 assert not errs,(lang,errs)
 assert not missing,('not translated',lang,sorted(missing))
 print(f'ok {lang}: {len(d)} strings')
langs=re.findall(r'"([a-z]{2})"',re.search(r'langs\[\] = \{([^}]*)\}',(root/'src'/'prefs.c').read_text()).group(1))
assert sorted(langs)==sorted(re.findall(r"([a-z]{2}):'",re.search(r'I18N_LANGS=\{([^}]*)\}',(root/'web'/'i18n.js').read_text(encoding='utf-8')).group(1))),'src/prefs.c and web/i18n.js list different languages'
assert sorted(langs)==sorted(['en']+[p.stem for p in (root/'web'/'lang').glob('*.json')]),'a language file is missing or not registered'
chosen=[a for a in sys.argv[1:] if not a.startswith('-')] or [l for l in langs if l!='en']
for l in chosen:walk(l)
print('PASS: the interface is translated in '+', '.join(chosen))
