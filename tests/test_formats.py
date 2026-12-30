"""Structured bank files (OFX, QFX, QIF, MT940, CAMT.053): exact values, balances, currency guard, duplicates, damaged input."""
import pathlib,random
from qp_server import Server,root
FIX=root/'tests'/'fixtures'/'intl'
read=lambda n:(FIX/n).read_bytes().decode('utf-8')
def rows(s,j):
 out={}
 for t in s.get('/api/transactions')['transactions']:out[t['description']]=(t['date'],t['type'],t['amount_minor'])
 for x in s.post('/api/import/page',{'batch_id':j['batch_id'],'limit':100})['items']:out[x['description']]=(x['date'],'held:'+x['direction'],x['amount_minor'])
 return out
def imp(s,name,undo=True,**kw):
 j=s.job(name,text=read(name),**kw);assert j['state']=='completed',j
 r=rows(s,j)
 if undo:s.post('/api/import/undo',{'batch_id':j['batch_id']})
 return j,r
with Server(18797) as s:
 # currency guard: a USD file in an INR ledger is never added on its own
 j,r=imp(s,'us_checking.ofx');assert all(v[1].startswith('held') for v in r.values()) and 'USD' in j['warnings'],(j,r)
 s.post('/api/prefs',{'currency':'USD','locale':'en-US'})
 j,r=imp(s,'us_checking.ofx',undo=False)
 assert r=={'BOOKS & MORE CARD 0000':('2026-11-02','expense',4250),'ACME CORP PAYROLL':('2026-11-05','income',190000),'TO SAVINGS':('2026-11-06','transfer',20000),'(cheque 1043)':('2026-11-07','expense',7500)},r
 assert j['provider']=='ofx' and j['result']['invalid']==0,j
 j,_=imp(s,'us_checking.ofx',undo=False);assert j['result']['duplicates']==4 and j['result']['imported']==0,j
 s.post('/api/import/undo',{'batch_id':1})
with Server(18797) as s:
 s.post('/api/prefs',{'currency':'USD','locale':'en-US'})
 j,r=imp(s,'card.qfx');assert r=={'Café Example':('2026-11-03','expense',1820),'PAYMENT THANK YOU':('2026-11-09','held:incoming',25000)},r
 j,r=imp(s,'export.qif');assert r=={'Rent November':('2026-11-03','expense',104250),'Employer Inc':('2026-11-25','income',190000),'To savings':('2026-11-26','transfer',10000)},r
 # an explicit order that the file contradicts gives invalid rows, never a silently wrong date
 j,r=imp(s,'export.qif',date_order='dmy');assert j['result']['invalid']==2 and r['Rent November'][0]=='2026-03-11',(j,r)
 s.post('/api/prefs',{'currency':'EUR','locale':'de-DE'})
 j,r=imp(s,'de_mt940.sta')
 assert r=={'Hausverwaltung Beispiel Miete November 2026':('2026-11-02','expense',85000),'Beispiel GmbH Gehalt':('2026-11-05','income',245000),'Erstattung Lastschrift':('2026-11-10','refund',1230)},r
 assert j['result']['recon']=='reconciled',j
 j,r=imp(s,'camt053.xml')
 assert r=={'Stadtwerke Beispiel Strom & Gas':('2026-11-17','expense',7450),'Beispiel GmbH Gehalt':('2026-11-20','income',150000)},r
 assert j['result']['recon']=='reconciled',j
 # balances that do not add up hold every row
 bad=read('camt053.xml').replace('1525.50','1525.51');j=s.job('bad.xml',text=bad);r=rows(s,j)
 assert j['result']['recon']=='mismatch' and all(v[1].startswith('held') for v in r.values()),(j,r);s.post('/api/import/undo',{'batch_id':j['batch_id']})
 # damaged files: the server must survive, whatever it makes of them
 rnd=random.Random(7)
 for name in ('us_checking.ofx','card.qfx','export.qif','de_mt940.sta','camt053.xml'):
  text=read(name)
  for _ in range(14):
   t=list(text)
   for _ in range(rnd.randint(1,40)):t[rnd.randrange(len(t))]=rnd.choice('<>/:?^&;,.-0D')
   s.job(name,text=''.join(t)[:rnd.randint(200,len(t))])
 assert s.get('/api/health')['ok']
print('PASS: OFX, QFX, QIF, MT940, CAMT.053')
