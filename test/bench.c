// Measures what the mod costs. Usage: bench.exe <Starfield dir\>
#define start testStart
#include "test.c"
#undef start
static LONGLONG qpf; static LONGLONG now(void){ LARGE_INTEGER t; QueryPerformanceCounter(&t); return t.QuadPart; }
static u32 ns(LONGLONG t,int n){ return (u32)((now()-t)*1000000000/qpf/n); }   // per call
static u64 heapBytes(void){ PROCESS_HEAP_ENTRY e; e.lpData=0; u64 n=0; while(HeapWalk(GetProcessHeap(),&e)) if(e.wFlags&PROCESS_HEAP_ENTRY_BUSY) n+=e.cbData+e.cbOverhead; return n; }
static void quiet(void *self,void *a,void *obj,u64 w){ (void)self;(void)a;(void)obj;(void)w; }
#define EACH(what,N,code) { u32 best=~0u; for(int r=0;r<5;r++){ LONGLONG t0=now(); for(int i=0;i<(N);i++){ code; } u32 x=ns(t0,N); if(x<best) best=x; } say("%6u ns  %s\n",best,what); }
void benchStart(void){
    int c; wchar_t **v=CommandLineToArgvW(GetCommandLineW(),&c); LARGE_INTEGER f; QueryPerformanceFrequency(&f); qpf=f.QuadPart;
    ON=DEFAULTS; ON.enabled=1; ON.bottom=1; lstrcpyW(g_dataDir,v[1]); lstrcatW(g_dataDir,L"Data\\"); g_set=ON; g_textLang=&T_text; g_settingsFound=1; g_assign=fakeAssign;
    static const u8 undo[]={0x41,0x5c,0x5f,0x5e,0x5d}, undoSend[]={0x48,0x83,0xc4,0x20,0x5f};
    ctorFn=stub(SIG_CTOR,15,undo,0,fakeCtor); lookFn=stub(SIG_LOOKUP,14,undo,5,fakeLookup); idxFn=stub(SIG_SENDINDEX,14,undoSend,5,quiet); nameFn=stub(SIG_SENDNAME,14,undoSend,5,quiet);
    Places at={(u8*)ctorFn,(u8*)lookFn,(u8*)idxFn,(u8*)nameFn}; install(&at);
    StringTable tmp; for(int k=0;k<7;k++) fakeCtor(&tmp,PL[k],".ILSTRINGS",1);      // index + file cache warm
    u64 h0=heapBytes(); LONGLONG t=now(); for(int k=0;k<7;k++) fakeCtor(&T[k],PL[k],".ILSTRINGS",1); u32 plain=ns(t,1000000); u64 h1=heapBytes();
    t=now(); for(int k=0;k<7;k++) addTable(&T[k],PL[k]); say("loading: second language %u ms (the game's own tables in this test %u ms)\n",ns(t,1000000),plain); u64 h2=heapBytes();
    say("memory: game's tables %u KB, second language %u KB\n",(u32)((h1-h0)>>10),(u32)((h2-h1)>>10));
    static Str o; u32 lines=0; u64 own=0, both=0; t=now(); for(int k=0;k<7;k++) for(u32 i=0;i<T[k].count;i++){ char *s=storeLine(&T[k],T[k].entries[i].id); lines++; if(s){ const Entry *e=&T[k].entries[i]; own+=lstrlenA((char*)T[k].data+e->off+4); both+=lstrlenA(s); xfree(s); } }
    say("%u lines: %u ms for all, texts grow from %u KB to %u KB\n",lines,ns(t,1000000),(u32)(own>>10),(u32)(both>>10));
    u8 *e=xalloc(0x18+4000); memset(e,0,0x18); u64 uv[4]={0,0,0,(u64)e}; lstrcpyA((char*)e+0x18,"An ordinary interface text");
    EACH("ordinary text, by index, without the mod",1000000,g_sendIndex(uv,0,&o,0)) EACH("ordinary text, by index",1000000,idxFn(uv,0,&o,0))
    EACH("ordinary text, by name, without the mod",1000000,g_sendName(uv,0,&o,(u64)"sSomeOtherField")) EACH("ordinary text, by name",300000,nameFn(uv,0,&o,(u64)"sSomeOtherField"))
    lookFn(&T[0],0x1478,&o); lstrcpyA((char*)e+0x18,o.s); EACH("dual subtitle",100000,idxFn(uv,0,&o,0))
    EACH("following the settings (every 600 ms)",20000,refreshLanguage())
    { u64 sum=0; int was=0; for(int i=0;i<200;i++){ LONGLONG q=now(); tapped('J',&was); tapped('U',&was); sum+=now()-q; Sleep(10); } say("%6u ns  looking at both keys, 10 ms apart\n",(u32)(sum*1000000000/qpf/200)); }
    { int n=0; t=now(); while(ns(t,1000000)<1000){ Sleep(10); n++; } say("Sleep(10) returns %d times a second\n",n); }
    ExitProcess(0);
}
