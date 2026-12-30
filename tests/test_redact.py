"""Redaction: nothing personal survives, the layout and the dates do, and the redacted text still parses."""
import re
from qp_server import Server,root
T='''EXAMPLE NATIONAL BANK            Statement of account
Mr Arjun Verma                   Account Number: 123456789012
12 Lake View Road, Pune 411001   IFSC: EXMP0001234  arjun.verma@mail.example  arjun@okbank
Email: Zoë_K@ex.org   आरव शर्मा   PAN ABCDE1234F
Date         Narration                                  Withdrawal Amt.   Deposit Amt.   Closing Balance
01/11/2026   UPI/123456789012/SWIGGY/arjun@okbank              ₹450.00         0.00        ₹9,550.00
02 Nov 2026  SALARY ACME INDUSTRIES                               0.00    50,000.00        59,550.00
'''
with Server(18800) as s:
 out=s.post('/api/redact',{'text':T})['text']
 for w in ('Arjun','Verma','EXAMPLE','NATIONAL','Lake','Pune','411001','123456789012','EXMP','arjun','mail','okbank','Zoë','Zo','आरव','ABCDE','SWIGGY','ACME','INDUSTRIES','450.00','9,550','50,000'):assert w not in out,(w,out)
 for w in ('01/11/2026','02 Nov 2026','Withdrawal Amt.','Closing Balance','UPI','SALARY','Statement of account','₹','0.00'):assert w in out,(w,out)
 a,b=T.split('\n'),out.split('\n');assert len(a)==len(b)
 for x,y in zip(a,b):
  if x.isascii():assert len(x)==len(y) and [c.isspace() for c in x]==[c.isspace() for c in y],(x,y)
 assert s.post('/api/redact',{'text':T})['text']!=out  # digits are random, not a reversible mapping
 j=s.job('r.txt',text=out);assert j['result']['detected']==2 and j['result']['invalid']==0,j
 # on Windows the app only uses its own copy in runtime/poppler, which the tests do not have
 import base64,os;pdf=(root/'samples'/'TEST_TEXT_STATEMENT.pdf').read_bytes()
 r=s.post('/api/redact',{'base64':base64.b64encode(pdf).decode()});import shutil
 if os.name!='nt' and shutil.which('pdftotext'):assert r['ok'] and len(r['text'])>50,r
 assert s.post('/api/redact',{'text':'   '})['ok'] is False and s.post('/api/redact',{'base64':'AAAA'})['ok'] is False
 assert not list((s.dir/'data').glob('redact-*'))
print('PASS: redaction')
