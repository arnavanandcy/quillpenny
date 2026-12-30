"""Exports (CSV, JSON, Excel), backup, restore and the unlimited transaction list."""
import csv,io,json,re,sqlite3,xml.etree.ElementTree as ET,zipfile
from qp_server import Server
def raw_post(s,path,data):
 import http.client
 c=http.client.HTTPConnection('127.0.0.1',s.port,timeout=60);c.request('POST',path,body=data,headers={'X-Quillpenny-Token':s.token,'Content-Type':'application/octet-stream'});r=json.loads(c.getresponse().read());c.close();return r
NASTY='=HYPERLINK("http://x","क ₹ & <b>")'
with Server(18798) as s:
 s.post('/api/profile',{'nickname':'Asha'});s.post('/api/prefs',{'currency':'EUR','locale':'de-DE'})
 rows=[{'date':'2026-11-%02d'%(1+i%28),'description':'Row %d'%i,'type':'expense','category':'Food','amount':'1.01','notes':''} for i in range(1999)]
 rows.append({'date':'2024-02-29','description':NASTY,'type':'income','category':'Other','amount':'1234567.89','notes':'line1\nline2, "q"'})
 assert s.post('/api/import/batch',{'transactions':rows})['imported']==2000
 s.post('/api/budgets',{'month':'2026-11','category':'Food','amount':'50'});s.post('/api/rules',{'keyword':'ROW','category':'Food'})
 # the list is complete (it used to stop at 1,500 rows, which made period totals and budget details too low)
 tx=s.get('/api/transactions')['transactions'];assert len(tx)==2000 and tx[-1]['description']==NASTY and tx[-1]['notes']=='line1\nline2, "q"'
 r,d=s.raw('GET','/api/export/csv');assert r.getheader('Content-Type').startswith('text/csv')
 c=list(csv.reader(io.StringIO(d.decode('utf-8-sig'))));assert c[0]==['Date','Description','Amount','Type','Category','Notes'] and len(c)==2001
 assert c[1]==['2024-02-29',"'"+NASTY,'1234567.89','income','Other','line1\nline2, "q"'],c[1]
 j=s.get('/api/export/json');assert len(j['transactions'])==2000 and j['currency']=='EUR' and j['transactions'][0]['amount_minor']==123456789 and j['budgets'][0]['limit_minor']==5000 and j['rules'][0]['keyword']=='ROW'
 r,d=s.raw('GET','/api/export/xlsx');z=zipfile.ZipFile(io.BytesIO(d));assert z.testzip() is None
 for n in z.namelist():ET.fromstring(z.read(n))
 ns={'m':'http://schemas.openxmlformats.org/spreadsheetml/2006/main'};sh=ET.fromstring(z.read('xl/worksheets/sheet1.xml')).findall('.//m:row',ns);assert len(sh)==2001
 cells=sh[1].findall('m:c',ns);assert cells[0].find('m:v',ns).text=='45351' and cells[1].find('.//m:t',ns).text==NASTY and cells[2].find('m:v',ns).text=='1234567.89'
 try:
  import openpyxl
  wb=openpyxl.load_workbook(io.BytesIO(d));w=wb['Transactions'];assert w['A2'].value.date().isoformat()=='2024-02-29' and w['C2'].value==1234567.89 and wb['By month']['C3'].value==2018.99,(w['A2'].value,wb['By month']['C3'].value)
 except ImportError:pass
 # backup, change, restore
 _,bak=s.raw('POST','/api/backup',{});assert bak[:15]==b'SQLite format 3' and len(list((s.dir/'data'/'backup').glob('quillpenny-backup-*.db')))==1
 s.post('/api/transactions',{'date':'2026-12-01','description':'After backup','type':'expense','category':'Food','amount':'9'});s.post('/api/prefs',{'currency':'USD'})
 r=raw_post(s,'/api/restore',bak);assert r=={'ok':True,'transactions':2000},r
 assert s.get('/api/prefs')['currency']=='EUR' and not any(t['description']=='After backup' for t in s.get('/api/transactions')['transactions'])
 saved=list((s.dir/'data'/'backup').glob('before-restore-*.db'));assert len(saved)==1
 c=sqlite3.connect(saved[0]);assert c.execute("select count(*) from transactions").fetchone()[0]==2001;c.close()
 assert not list((s.dir/'data').glob('restore-upload*'))
 s.post('/api/transactions',{'date':'2026-12-02','description':'Still writable','type':'expense','category':'Food','amount':'9'})
 # refused files change nothing
 def made(sql,name):
  p=s.dir/name;c=sqlite3.connect(p);c.executescript(sql);c.close();return p.read_bytes()
 good=s.dir/'good.db';good.write_bytes(bak)
 def tweak(sql,name):
  p=s.dir/name;p.write_bytes(bak);c=sqlite3.connect(p);c.executescript(sql);c.commit();c.close();return p.read_bytes()
 for label,data,want in [('text',b'hello'*200,'Choose a Quillpenny'),('other',made('create table x(a);','o.db'),'not a Quillpenny'),('trigger',tweak("create trigger t after insert on transactions begin delete from budgets; end;",'t.db'),'triggers'),
   ('newer',tweak('pragma user_version=99;','n.db'),'newer version'),('values',tweak("update transactions set amount_minor=-5 where id=1;",'v.db'),'impossible'),('damaged',bak[:4096]+b'\xff'*4096+bak[8192:],None),('cut',bak[:len(bak)//2],None)]:
  r=raw_post(s,'/api/restore',data);assert r['ok'] is False and (want is None or want in r['error']),(label,r)
 assert len(s.get('/api/transactions')['transactions'])==2001
 # a backup from an older version (fewer tables and columns) still restores
 old=tweak("drop table app_settings;alter table import_batches drop column detected;",'old.db') if sqlite3.sqlite_version_info>=(3,35) else tweak("drop table app_settings;",'old.db')
 assert raw_post(s,'/api/restore',old)=={'ok':True,'transactions':2000}
 assert s.get('/api/prefs')['currency']=='INR'
print('PASS: CSV, JSON, Excel, backup, restore, full transaction list')
