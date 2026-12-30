"""Accounts, currencies without decimals, and repeating payments."""
from qp_server import Server
JP='''Example Bank   Statement
Date          Description                 Withdrawal      Deposit       Balance
2026-11-02    Konbini                          850                      99,150
2026-11-05    Salary Example KK                           250,000       349,150
2026-11-09    Train pass                    12,400                      336,750
'''
CL='''Banco Ejemplo   Cartola
Fecha         Concepto                       Cargo          Abono          Saldo
02-11-2026    Supermercado                 $12.990                      $487.010
05-11-2026    Sueldo Ejemplo SA                         $1.200.000    $1.687.010
'''
with Server(18805) as s:
 cur=s.get('/api/prefs')['currencies'].split();assert len(cur)==len(set(cur))>=140 and {'JPY','KRW','BRL','NGN','IDR','TRY','SAR'}<=set(cur) and not {'KWD','BHD','OMR'}&set(cur)
 for c in cur:assert s.post('/api/prefs',{'currency':c})['currency']==c
 for c in ('KWD','AED A','ED ','XXX'):assert s.post('/api/prefs',{'currency':c}).get('error'),c
 # yen: whole numbers are money, but only under a money column
 s.post('/api/prefs',{'currency':'JPY','locale':'ja-JP'})
 assert s.post('/api/accounts',{'name':'Main','bank':'Example','rate':'0.20'})['ok']
 j=s.job('jp.txt',text=JP,account_id=1);assert j['result']['recon']=='reconciled' and j['result']['imported']==3,j
 t={x['description']:(x['type'],x['amount_minor'],x['account_id']) for x in s.get('/api/transactions')['transactions']}
 assert t=={'Konbini':('expense',85000,1),'Salary Example KK':('income',25000000,1),'Train pass':('expense',1240000,1)},t
 a=s.get('/api/accounts');x=a['accounts'][0];assert x['balance']==33675000 and x['balance_date']=='2026-11-09' and x['transactions']==3 and x['interest']==67350,a
 assert 'You spent JPY 13250 in 2026-11.' in s.post('/api/ask',{'question':'top','month':'2026-11'})['plain']
 # an older statement never overwrites a newer balance
 s.job('old.txt',text=JP.replace('2026-11','2026-10'),account_id=1);assert s.get('/api/accounts')['accounts'][0]['balance_date']=='2026-11-09'
 s.post('/api/prefs',{'currency':'CLP','locale':'es-CL'})
 j=s.job('cl.txt',text=CL);r=[(x['date'],x['type'],x['amount_minor']) for x in s.get('/api/transactions')['transactions'] if 'upermercado' in x['description'] or 'Sueldo' in x['description']]
 assert sorted(r)==[('2026-11-02','expense',1299000),('2026-11-05','income',120000000)],(j,r)
with Server(18805) as s:
 for b in ({'name':''},{'name':'x','balance':'1.234'},{'name':'x','rate':'101'},{'name':'x','min_balance':'-5'},{'name':'x','balance_date':'2026-13-01'}):assert s.post('/api/accounts',b)['ok'] is False,b
 s.post('/api/accounts',{'name':'Savings','bank':'B','balance':'100000','balance_date':'2026-11-30','min_balance':'0','rate':'6.5'})
 s.post('/api/accounts',{'name':'Old','balance':'9000','min_balance':'10000','rate':'2.5','fee':'150'})
 a=s.get('/api/accounts');old,sav=a['accounts'];assert (old['name'],old['below_min'],old['interest'],old['locked_cost'])==('Old',True,22500,40000),old
 assert a['total']==10900000 and a['locked_cost']==40000 and a['fees']==15000 and sav['locked_cost']==0,a
 s.post('/api/accounts',{'id':old['id'],'name':'Old 2','balance':'-20.50','rate':'2.5'});assert [x['balance'] for x in s.get('/api/accounts')['accounts'] if x['name']=='Old 2']==[-2050]
 # recurring payments, per account
 for m in range(6,12):
  for n,amt,acc in (('Streaming','499',sav['id']),('Rent',str(12000+m),0),('Shoes',str(500*m),0)):
   s.post('/api/transactions',{'date':f'2026-{m:02d}-05','description':n,'type':'expense','category':'Other','amount':amt,'account_id':acc})
 for d in ('01','08','15','22'):s.post('/api/transactions',{'date':f'2026-11-{d}','description':'Cafe','type':'expense','category':'Food','amount':'100'})
 for m in (1,2,3):s.post('/api/transactions',{'date':f'2026-0{m}-05','description':'Old gym','type':'expense','category':'Health','amount':'900'})
 q=lambda **k:s.post('/api/ask',{'question':'recurring','month':'2026-11',**k})['plain']
 p=q();assert 'Streaming: about INR 499.00 a month, paid in 6 months.' in p and 'Rent: about INR 12008.50' in p and 'Shoes' not in p and 'Cafe' not in p and 'gym' not in p and 'INR 12507.50 a month, or INR 150090.00 a year' in p,p
 p=q(account_id=sav['id']);assert 'Streaming' in p and 'Rent' not in p,p
 t=[x for x in s.get('/api/transactions')['transactions'] if x['description']=='Rent'][0];b={k:t[k] for k in ('date','description','type','category')};b['amount']='1'
 s.raw('PUT',f"/api/transactions/{t['id']}",{**b,'account_id':sav['id']});g=lambda:[x for x in s.get('/api/transactions')['transactions'] if x['id']==t['id']][0]['account_id'];assert g()==sav['id']
 s.raw('PUT',f"/api/transactions/{t['id']}",b);assert g()==sav['id']  # not mentioned: kept
 n=len(s.get('/api/transactions')['transactions']);s.raw('DELETE',f"/api/accounts/{sav['id']}");assert g()==0 and len(s.get('/api/transactions')['transactions'])==n and len(s.get('/api/accounts')['accounts'])==1
print('PASS: accounts, currencies without decimals, repeating payments')
