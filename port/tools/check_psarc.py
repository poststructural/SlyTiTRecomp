"""Check a PSARC: header, table of contents, and inflate a few entries spread over the file."""
import struct, sys, zlib, hashlib
f=open(sys.argv[1],'rb'); h=f.read(32); magic,ver,comp,tocl,es,n,bs,fl=struct.unpack('>4sI4sIIIII',h)
print(magic,'version 0x%X'%ver,comp,'toc',tocl,'entry',es,'files',n,'block 0x%X'%bs,'flags',fl)
t=f.read(tocl-32); f.seek(0,2); size=f.tell(); E=[]
for i in range(n):
    e=t[i*es:(i+1)*es]; E.append((e[:16],struct.unpack('>I',e[16:20])[0],int.from_bytes(e[20:25],'big'),int.from_bytes(e[25:30],'big')))
z=t[n*es:]; w=2 if bs<=0x10000 else 3; Z=[int.from_bytes(z[i:i+w],'big') for i in range(0,len(z)//w*w,w)]
print('offsets ok',all(o<size for _,_,_,o in E),'max offset',max(o for *_,o in E),'file size',size,'blocks',len(Z),'needed',max(b+-(-l//bs) for _,b,l,_ in E))
def get(i):
    _,b,l,o=E[i]; f.seek(o); r=bytearray()
    while len(r)<l:
        c=Z[b]; b+=1; d=f.read(c or bs)
        r+= zlib.decompress(d) if c and d[:1]==b'\x78' else d
    return bytes(r[:l])
names=get(0).decode().split('\n'); print('manifest',len(names),names[:5])
bad=0; order=sorted(range(1,n),key=lambda i:E[i][3]); pick=order[::max(1,len(order)//200)]+order[-3:]; past=0
pick=[i for i in pick if E[i][2]<40<<20]
for i in pick:
    nm=names[i-1]; ok=any(hashlib.md5(x.encode()).digest()==E[i][0] for x in (nm,nm.upper(),nm.lower(),nm.lstrip('/')))
    try: ok=ok and len(get(i))==E[i][2]
    except Exception as x: ok=False; print(nm,x)
    bad+=not ok; past+=E[i][3]>2**32
print('sampled',len(pick),'past 4 GB',past,'bad',bad)
i=order[-1]; d=get(i); print('last:',names[i-1],'offset',E[i][3],'size',len(d),d[:16].hex())
