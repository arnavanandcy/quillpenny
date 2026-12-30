"""A scanned PDF is read with Tesseract when it is installed; every row waits for review. Skipped without Tesseract."""
import io,shutil,sys
from qp_server import Server,root
if not shutil.which('tesseract') or not shutil.which('pdftoppm'):print('SKIP: Tesseract or pdftoppm is not installed');sys.exit(0)
from reportlab.lib.pagesizes import A4,landscape
from reportlab.lib.utils import ImageReader
from reportlab.pdfgen import canvas
from PIL import Image,ImageDraw,ImageFont
LINES=['Example Bank statement of account','Date          Description               Withdrawal      Deposit      Balance','03/11/2026    CORNER SHOP                   150.00                    9,850.00','15/11/2026    SALARY EXAMPLE LTD                       20,000.00     29,850.00','21/11/2026    ELECTRICITY BILL              725.50                   29,124.50']
img=Image.new('L',(2600,1200),255);d=ImageDraw.Draw(img);f=ImageFont.truetype(str(root/'tests'/'fonts'/'DejaVuSansMono.ttf'),44)
for i,l in enumerate(LINES):d.text((60,80+i*90),l,font=f,fill=0)
b=io.BytesIO();c=canvas.Canvas(b,pagesize=landscape(A4));c.drawImage(ImageReader(img),20,150,800,370);c.showPage();c.save()
with Server(18801) as s:
 j=s.job('scan.pdf',data=b.getvalue());assert j['state']=='completed',j
 assert j['result']['route']=='OCR' and j['result']['imported']==0 and 'OCR' in j['warnings'],j
 r={x['date']:(x['amount_minor'],x['direction']) for x in s.post('/api/import/page',{'batch_id':j['batch_id'],'limit':50})['items']}
 assert r=={'2026-11-03':(15000,'outgoing'),'2026-11-15':(2000000,'incoming'),'2026-11-21':(72550,'outgoing')},r
 assert not [p for p in (s.dir/'data'/'staging').iterdir()]
print('PASS: OCR import')
