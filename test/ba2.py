# Minimal BA2 (GNRL) reader for verify.py
import struct,zlib
def index(p):
    f=open(p,'rb'); m,v,t,n,no=struct.unpack('<4sI4sIQ',f.read(24))
    if m!=b'BTDX' or t!=b'GNRL': return v,t,{}
    if v in(2,3): f.read(8 if v==2 else 12)
    r=[struct.unpack('<I4sIIQIII',f.read(36)) for _ in range(n)]; f.seek(no); o={}
    for e in r:
        l,=struct.unpack('<H',f.read(2)); o[f.read(l).decode('utf8','replace').replace('\\','/').lower()]=(e[4],e[5],e[6])
    return v,t,o
def read(p,e):
    f=open(p,'rb'); f.seek(e[0]); d=f.read(e[1] or e[2]); return zlib.decompress(d) if e[1] else d
def strings(d):
    n,=struct.unpack_from('<I',d); b=8+8*n; o={}
    for i in range(n):
        k,q=struct.unpack_from('<II',d,8+8*i); l,=struct.unpack_from('<I',d,b+q); o[k]=d[b+q+4:b+q+4+l].rstrip(b'\0')
    return o
