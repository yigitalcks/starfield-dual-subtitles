# Independent check of test.exe's output. Usage: verify.py <Starfield dir> <out> [mode...]
import sys,struct,glob,os
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__))); import ba2
G=sys.argv[1]; d=open(sys.argv[2],'rb').read(); only={int(x) for x in sys.argv[3:]}; T={}
for p in glob.glob(G+'/Data/*.ba2'):
    ix=ba2.index(p)[2]
    for k in ix:
        if k.endswith(('_en.ilstrings','_de.ilstrings','_fr.ilstrings','_it.ilstrings')): T[k[8:-10]]=ba2.strings(ba2.read(p,ix[k]))
N=['starfield','shatteredspace','sfbgs050','sfbgs00d','sfbgs003','sfbgs004','constellation']
A,B=b'#E0A040',b'#5AA9FF'
def lab(c,l): return b"<font color='"+c+b"'>["+l.upper().encode()+b"]</font> "
def dual(t,b,x,y): return lab(A,t)+x+b"<br>"+lab(B,b)+b"<font color='"+B+b"'>"+y+b"</font>"
def plain(t,b,x,y): return b"<font color='#112233'>"+x+b"</font><br><font color='"+B+b"'>"+y+b"</font>"
def off(t,b,x,y): return x
def hint(t,b,x,y): return x+b"<br><font color='"+B+b"'>Choose the second subtitle's language: F1, Dual Subtitles</font>"
# mode: game text, languages loaded when the lines were stored, top, bottom, format
M={0:('en',['de'],'en','de',dual),1:('en',['de'],'en','de',off),6:('en',['de'],'en','de',dual),2:('en',['de'],'en','fr',plain),
   7:('en',['de'],'de','en',dual),8:('en',['de'],'fr','it',dual),9:('en',['fr','it'],'fr','it',dual),10:('en',['fr','it'],'it','en',dual),11:('en',['fr','it'],'fr','it',off),
   3:('de',['en'],'en','de',dual),4:('de',['en'],'de','en',dual),5:('de',['en'],'en','fr',dual),12:('de',['en'],'en','de',off),
   13:('en',['de'],'en','de',off),14:('de',['en'],'de','en',off)}   # second subtitle off, as at first start
M.update({15:('de',[],'de','fr',off),17:('de',[],'de','fr',hint),16:('de',[],'de','fr',dual)})   # lines stored while no second language was chosen
def expected(mode,i,k):
    g,st,t,b,f=M[mode]; get=lambda l:T.get(N[i]+'_'+l,{}).get(k,b''); w=get(g)
    if not w or st and not any(get(l) and get(l)!=w for l in st): return w,0       # nothing was stored for this line
    if f is hint: return f(t,b,w,b''),1
    have={g:w,**{l:get(l) for l in st if get(l)}}
    def text(l): return have.get(l) or (get(l) if b'<' not in get(l) else b'')
    x=(t,text(t)); y=(b,text(b))
    if not x[1]: x=next(((l,v) for l,v in have.items() if l!=b),(None,b''))
    if not y[1]: y=next(((l,v) for l,v in have.items() if l!=t and l!=x[0]),(None,b''))
    if not x[1]: x,y=y,(None,b'')
    return (f(x[0],y[0],x[1],y[1]),f is not off) if y[1] and x[1]!=y[1] else (x[1],0)
o=n=bad=du=fell=0; seen={}
while o<len(d):
    i,k,l=struct.unpack_from('<III',d,o); s=d[o+12:o+12+l]; o+=12+l; mode,i=i>>8,i&255
    if only and mode not in only: continue
    n+=1; w,two=expected(mode,i,k); du+=two
    if s!=w:
        bad+=1
        if bad<4: print('BAD',mode,s,w)
    seen[mode,i]=seen.get((mode,i),0)+1
    if k==0x1478 and i==0: print(mode,s.decode())
print('checked',n,'dual',du,'mismatches',bad); assert not bad and all(seen.get((m,i),0)==len(T[N[i]+'_'+M[m][0]]) for m in (only or M) for i in range(7))
