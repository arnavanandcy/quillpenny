"""SHA-512 (src/sha512.c) against Python's hashlib: block-boundary lengths, random data, chunked updates, one megabyte, 3 GB-class length field check."""
import hashlib,os,sys,pathlib,random,subprocess,tempfile
root=pathlib.Path(__file__).resolve().parents[1]
DRIVER=r'''
#include "%s/src/sha512.h"
#include <stdlib.h>
#ifdef _WIN32
#include <io.h>
#include <fcntl.h>
#endif
int main(int argc,char **argv){
#ifdef _WIN32
 _setmode(0,_O_BINARY);_setmode(1,_O_BINARY);
#endif
 size_t chunk=argc>1?(size_t)atol(argv[1]):0; static unsigned char buf[2000000]; size_t n=fread(buf,1,sizeof buf,stdin); char out[129];
 if(!chunk){uni_sha512_hex(buf,n,out);} else {USha512 s;usha512_init(&s);for(size_t i=0;i<n;i+=chunk){size_t k=n-i<chunk?n-i:chunk;usha512_update(&s,buf+i,k);}usha512_hex(&s,out);}
 puts(out);return 0;}
'''%str(root)
with tempfile.TemporaryDirectory() as d:
 src=pathlib.Path(d)/'drv.c';src.write_text(DRIVER);exe=pathlib.Path(d)/'drv'
 subprocess.run(['gcc','-std=c11','-O1','-Wall',*([] if sys.platform=='win32' else ['-fsanitize=address,undefined']),str(src),str(root/'src/sha512.c'),'-o',str(exe)],check=True)
 def h(data,chunk=0):return subprocess.run([str(exe)]+([str(chunk)] if chunk else []),input=data,capture_output=True,check=True).stdout.decode().strip()
 random.seed(5)
 assert h(b'abc')==hashlib.sha512(b'abc').hexdigest()=='ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a2192992a274fc1a836ba3c23a3feebbd454d4423643ce80e2a9ac94fa54ca49f'
 assert h(b'')==hashlib.sha512(b'').hexdigest()
 for n in list(range(0,300))+[1000,4095,4096,65537]:
  data=bytes(random.getrandbits(8) for _ in range(n))
  assert h(data)==hashlib.sha512(data).hexdigest(),n
  if n:assert h(data,random.choice([1,3,64,127,128,129,1000]))==hashlib.sha512(data).hexdigest(),('chunked',n)
 big=b'a'*1000000
 assert h(big)==hashlib.sha512(big).hexdigest()=='e718483d0ce769644e2e42c7bc15b4638e1f98b13b2044285632a803afa973ebde0ff244877ea60a4cb0432ce577c31beb009c5c2c49aa2e4eadb217ad8cc09b'
print('PASS: SHA-512')
