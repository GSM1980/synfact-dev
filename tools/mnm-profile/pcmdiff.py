import sys, wave
from array import array
from math import log10
def read(p):
    with wave.open(p) as f:
        a=array('h'); a.frombytes(f.readframes(f.getnframes())); return a
a,b=read(sys.argv[1]),read(sys.argv[2])
n=min(len(a),len(b))//8
for ch in range(8):
    x,y=a[ch::8][:n],b[ch::8][:n]
    first=next((i for i in range(n) if x[i]!=y[i]),None)
    if first is None: print(ch,'same'); continue
    # best lag
    best=min(range(-64,65),key=lambda L:sum(abs(x[i]-y[i+L]) for i in range(max(0,-L)+2000,min(n,n-L)-2000,7)))
    px=sum(v*v for v in x) or 1; er=sum((x[i]-y[i])**2 for i in range(n))
    print(ch,'first diff',first,'of',n,'lag',best,'err dB',round(10*log10(er/px),1) if er else None,'levels',round(10*log10((sum(v*v for v in y) or 1)/px),2))
