// Runs the real code against the installed game's files. Usage: test.exe <Starfield dir\> <out> [stress]
#include "../src/dualsubs.c"
static char *T_text="en"; static int errors;
static void say(const char *f,...){ char b[1024]; va_list a; va_start(a,f); int n=wvsprintfA(b,f,a); va_end(a); DWORD w; WriteFile(GetStdHandle(STD_OUTPUT_HANDLE),b,n,&w,0); }
static void expect(int ok,const char *what){ say("%s  %s\n",ok?"ok  ":"FAIL",what); errors+=!ok; }
static StringTable *fakeCtor(StringTable *t,const char *plugin,const char *ext,u8 mem){ // loads the game language like the game does
    AcquireSRWLockExclusive(&g_loadLock); char keep[16]; lstrcpyA(keep,g_lang); lstrcpyA(g_lang,T_text);
    u32 n; u8 *r=loadSecond(plugin,&n); lstrcpyA(g_lang,keep); ReleaseSRWLockExclusive(&g_loadLock);
    memset(t,0,sizeof *t); if(!r||!mem) return t;
    t->count=*(u32*)r; t->entries=xalloc(t->count*8); memcpy(t->entries,r+8,t->count*8);
    u32 h=8+t->count*8; t->data=xalloc(n-h); memcpy(t->data,r+h,n-h); xfree(r); return t;
}
typedef struct { char s[4000]; } Str;
static void *fakeAssign(void *o,const char *s){ lstrcpynA(((Str*)o)->s,s,4000); return o; }
static void fakeLookup(StringTable *t,u32 id,void *o){ const Entry *e=findId(t->entries,t->count,id); fakeAssign(o,e?(char*)t->data+e->off+4:""); }
static StringTable T[7]; static const char *PL[]={"Starfield.esm","ShatteredSpace.esm","SFBGS050","SFBGS00D","SFBGS003","SFBGS004","Constellation"};
static CtorFn ctorFn; static LookupFn lookFn; static SendFn idxFn, nameFn; static HANDLE out;
// Game string and UI value as in the game; every second string goes through the "next" pointer.
static Str shown; static void fakeSend(void *self,void *a,void *obj,u64 w){ (void)a; (void)w; lstrcpynA(((Str*)obj)->s,gameText(*(u8**)((u8*)self+0x18)),4000); }
static void show(const char *stored,Str *o,int linked,const char *field){
    u32 l=lstrlenA(stored)+1; u8 *e=xalloc(l+0x18), f[0x20]; memset(e,0,0x18); memcpy(e+0x18,stored,l); memset(f,0,0x20); *(u8**)(f+8)=e; *(u32*)(f+0x14)=2;
    u64 v[4]={1,2,3,(u64)(linked?f:e)}; if(field) nameFn(v,0,o,(u64)field); else idxFn(v,0,o,0); xfree(e);
}
static char **STORED[7];
static void storeAll(void){ static Str o; for(int i=0;i<7;i++){ if(!STORED[i]) STORED[i]=xalloc(T[i].count*8+8); else for(u32 k=0;k<T[i].count;k++) xfree(STORED[i][k]);
    for(u32 k=0;k<T[i].count;k++){ lookFn(&T[i],T[i].entries[k].id,&o); STORED[i][k]=xalloc(lstrlenA(o.s)+1); lstrcpyA(STORED[i][k],o.s); } } }
static void dump(int mode){
    static u8 buf[1<<20]; u32 n=0; DWORD w; static Str o;
    for(int i=0;i<7;i++) for(u32 k=0;k<T[i].count;k++){
        show(STORED[i][k],&o,k&1,k%3?"sSubtitleText":0); u32 l=lstrlenA(o.s), h[3]={i|mode<<8,T[i].entries[k].id,l};
        if(n+12+l>sizeof buf){ WriteFile(out,buf,n,&w,0); n=0; }
        memcpy(buf+n,h,12); memcpy(buf+n+12,o.s,l); n+=12+l;
    }
    WriteFile(out,buf,n,&w,0);
}
static void loadAll(void){ for(int i=0;i<7;i++) ctorFn(&T[i],PL[i],".ILSTRINGS",0); }
static u32 heapBlocks(void){ PROCESS_HEAP_ENTRY e; e.lpData=0; u32 n=0; while(HeapWalk(GetProcessHeap(),&e)) if(e.wFlags&PROCESS_HEAP_ENTRY_BUSY) n++; return n; }
static volatile LONG stop, looked, bad;
static int count(const char *s,const char *w){ int n=0,l=lstrlenA(w); for(;*s;s++) if(!memcmp(s,w,l)) n++; return n; }
static DWORD WINAPI reader(void *u){
    Str *o=xalloc(sizeof(Str)), *q=xalloc(sizeof(Str)); u32 k=(u32)(size_t)u*7919;
    for(;!stop;k+=31){ StringTable *t=&T[0]; lookFn(t,t->entries[k%t->count].id,q); show(q->s,o,k&1,0); InterlockedIncrement(&looked);
        int br=count(o->s,"<br>"),op=count(o->s,"<font "),cl=count(o->s,"</font>"); if(count(o->s," ds=")||br>1||op!=cl||(br&&op<1)||!o->s[0]) InterlockedIncrement(&bad); }
    return 0;
}
// menu mock
static const char *uiPress="";
static char uiLog[4000]; static int uiCombo=-1, uiWhich;
static void mText(const char*a,const char*b){ (void)b; lstrcatA(uiLog,a); lstrcatA(uiLog,"|"); } static BOOLEAN mCheck(const char*a,u8*v){ mText(a,0); if(!lstrcmpA(a,uiPress)){ *v=!*v; return 1; } return 0; }
static BOOLEAN mCombo(const char*a,int*v,const char*const i[],int n,int h){ (void)n;(void)h; mText(a,0); mText(i[0],0); if(uiCombo>=0&&!uiWhich--){ *v=uiCombo; return 1; } return 0; }
static BOOLEAN mColor(const char*a,float*c,int f){ (void)c;(void)f; mText(a,0); return 0; } static BOOLEAN mBtn(const char*a,Vec2 s){ (void)s; mText(a,0); return !lstrcmpA(a,uiPress); }
static void mSame(float a,float b){ (void)a;(void)b; } static void mSep(void){} static void mPush(int i,Vec4 c){ (void)i;(void)c; } static void mPop(int n){ (void)n; }

static void *stub(const u16 *sig,u32 n,const u8 *undo,u32 un,void *to){ // the game's real first bytes, then our stand-in
    u8 *f=VirtualAlloc(0,128,MEM_COMMIT|MEM_RESERVE,PAGE_EXECUTE_READWRITE); for(u32 i=0;i<n;i++) f[i]=(u8)sig[i];
    memcpy(f+n,undo,un); absJmp(f+n+un,to); return f;
}
static Settings ON;
static int picks(int t,int b){ int x,y; pickLines(&g_set,&x,&y); return x==t&&y==b; }
static void setLines(int t,int b){ g_set.top=t; g_set.bottom=b; refreshLanguage(); }
static void reload(void){ g_nTab=0; g_loaded[0]=g_loaded[1]=-2; loadAll(); storeAll(); }
static void pick(int which,int item){ uiWhich=which; uiCombo=item; drawPage(); uiCombo=-1; }
// freeze: stand-ins for the game's objects
static u8 fakeUi[0x600], *fakeUiPtr=fakeUi, fakeMain[0x500], *fakeMainPtr=fakeMain; static int pauses, resumes, wrongName; static u32 openMenu;
static void fakePause(void*u,void*name,u64 on){ *(LONG*)((u8*)u+0x4b4)+=(u8)on?1:-1; if(on) pauses++; else resumes++; wrongName|=lstrcmpA(*(char**)name,"Console")!=0; }
static u8 fakeOpen(void*u,void*name){ (void)u; return openMenu && !lstrcmpA(*(char**)name,"ChargenMenu"); }
static void *fakeIntern(void*o,const char*t){ *(const char**)o=t; return o; }
static void fakeTask(void*t){ void **vt=*(void***)t; ((void(*)(void*))vt[0])(t); ((void(*)(void*))vt[1])(t); }
static int subRuns; static void *tickArg; static void fakeSubs(void*a){ subRuns++; tickArg=a; }
static void testHeld(void){ // the real first bytes of the subtitle update, hooked like in the game
    static const u8 undo[]={0x41,0x5f,0x41,0x5e,0x41,0x5d,0x41,0x5c,0x5f,0x5e,0x5b,0x5d}; int x; LONG *c=(LONG*)(fakeUi+0x4b4); u8 *p=fakeMain+0x448;
    TickFn f=(TickFn)(g_frz.subsAt=stub(SIG_SUBS,16,undo,sizeof undo,fakeSubs)); expect(hookFreeze(),"freeze: subtitle update hooked");
    f(&x); expect(subRuns==1&&tickArg==&x,"freeze: subtitles update normally otherwise");
    *p=1; f(&x); expect(subRuns==2,"freeze: a real menu pause is left alone"); *p=0;
    setFrozen(1); f(&x); *p=1; f(&x); expect(subRuns==2&&*c==1,"freeze: subtitles stay while frozen");
    setFrozen(0); f(&x); expect(subRuns==2&&!*c,"freeze: subtitles survive the rest of the frame that continues");
    *p=0; f(&x); expect(subRuns==3,"freeze: subtitles update again afterwards");
    setFrozen(1); *p=1; f(&x); ++*c; watchFreeze(); f(&x); expect(subRuns==4&&*c==1&&!g_frozen,"freeze: a menu opened meanwhile gets the game's own behaviour"); *c=0; *p=0; f(&x);
}
static void testFreeze(u8 *m){
    expect(locateFreeze(m)&&(u8*)g_frz.main-m==0x5e71710&&(u8*)g_frz.ui-m==0x5fd9b80&&(u8*)g_frz.pause-m==0x2544a40&&(u8*)g_frz.isOpen-m==0x2544ec0&&g_frz.counter==0x4b4&&g_frz.subsAt-m==0x1ee03e0,"freeze: functions found in the real exe");
    AssignFn keep=g_assign; g_assign=fakeIntern; g_frz.main=&fakeMainPtr; g_frz.ui=&fakeUiPtr; g_frz.pause=fakePause; g_frz.isOpen=fakeOpen;
    LONG *c=(LONG*)(fakeUi+g_frz.counter);
    setFrozen(1); expect(!g_frozen&&!pauses,"freeze: nothing happens without SFSE's task queue"); g_frz.addTask=fakeTask;
    setFrozen(1); int ok=g_frozen&&*c==1&&pauses==1; watchFreeze(); ok&=g_frozen&&*c==1; setFrozen(0); expect(ok&&!g_frozen&&!*c&&resumes==1,"freeze: on and off");
    *c=1; setFrozen(1); expect(!g_frozen&&*c==1&&!g_wantFrozen,"freeze: ignored while a menu pauses the game"); *c=0;
    openMenu=1; setFrozen(1); expect(!g_frozen&&!*c&&!g_wantFrozen,"freeze: ignored in the character editor"); openMenu=0;
    setFrozen(1); ++*c; watchFreeze(); expect(!g_frozen&&*c==1,"freeze: released when a menu opens"); *c=0;
    setFrozen(1); *c=0; watchFreeze(); expect(!g_frozen&&!*c,"freeze: follows when the game ends the pause itself"); resumes++;
    setFrozen(1); Message msg={"SFSE",6,0,0}; onMessage(&msg); expect(!g_frozen&&!*c,"freeze: released before a save loads");
    setFrozen(1); setFrozen(1); setFrozen(0); setFrozen(0); expect(!*c&&pauses==resumes&&!wrongName,"freeze: every pause is undone once");
    testHeld();
    fakeUiPtr=0; setFrozen(1); expect(!g_frozen&&!g_wantFrozen,"freeze: safe before the game exists"); fakeUiPtr=fakeUi;
    g_set=ON; setKey(2,VK_F6); ok=g_set.freezeKey==VK_F6&&g_set.key=='J'; setKey(1,VK_F6); ok&=g_set.key==VK_F6&&!g_set.freezeKey; expect(ok,"one key cannot do both"); g_set=ON; g_dirty=0; g_assign=keep;
}
void start(void){
    int c; wchar_t **v=CommandLineToArgvW(GetCommandLineW(),&c); ON=DEFAULTS; ON.enabled=1; ON.bottom=1; setup(); lstrcpyW(g_dataDir,v[1]); lstrcatW(g_dataDir,L"Data\\"); g_set=ON;
    { DeleteFileW(g_iniPath); g_dirty=0; setup(); int f=g_dirty; saveSettings(); g_dirty=0; setup(); expect(f&&!g_dirty&&GetFileAttributesW(g_iniPath)!=INVALID_FILE_ATTRIBUTES,"settings file is created at first start only"); DeleteFileW(g_iniPath); g_set=ON; lstrcpyW(g_dataDir,v[1]); lstrcatW(g_dataDir,L"Data\\"); }
    wchar_t exe[600]; lstrcpyW(exe,v[1]); lstrcatW(exe,L"Starfield.exe");
    u8 *m=(u8*)LoadLibraryExW(exe,0,DONT_RESOLVE_DLL_REFERENCES); Places at;
    expect(m&&locate(m,&at)&&at.ctor-m==0x647820&&at.look-m==0x6491d0&&at.index-m==0x38c130&&at.name-m==0x38c180&&(u8*)g_assign-m==0x28cb9c0,"functions found in the real exe");
    expect((u8*)findSetting(m,"sLanguage:General")-m==0x5903c88,"text language setting found");
    testFreeze(m);
    { u8 **q=(u8**)(m+0x5903c80), *v0=q[1], *n0=q[3]; char *nm=xalloc(32), *val=xalloc(8); lstrcpyA(nm,"SLanguage:General"); lstrcpyA(val,"de"); q[1]=(u8*)val; q[3]=(u8*)nm;   // as the game leaves it after reading sLanguage=de
      g_textLang=findSetting(m,"sLanguage:General"); expect((u8*)g_textLang==(u8*)(q+1)&&textLang()==1,"text language found after an ini file changed it"); q[1]=v0; q[3]=n0; }
    findGameSettings();
    g_textLang=&T_text; g_assign=fakeAssign;
    static const u8 undo[]={0x41,0x5c,0x5f,0x5e,0x5d};
    ctorFn=stub(SIG_CTOR,15,undo,0,fakeCtor); lookFn=stub(SIG_LOOKUP,14,undo,5,fakeLookup); static const u8 undoSend[]={0x48,0x83,0xc4,0x20,0x5f}; idxFn=stub(SIG_SENDINDEX,14,undoSend,5,fakeSend); nameFn=stub(SIG_SENDNAME,14,undoSend,5,fakeSend);
    at=(Places){(u8*)ctorFn,(u8*)lookFn,(u8*)idxFn,(u8*)nameFn}; expect(install(&at),"hooks installed");
    static Str o; loadAll();
    if(c>3){
        HANDLE h[3]; for(size_t i=0;i<3;i++) h[i]=CreateThread(0,0,reader,(void*)(i+1),0,0);
        for(int i=0;i<24;i++){ AcquireSRWLockExclusive(&g_lock); g_set.top=i%10-1; g_set.bottom=i*7%10-1; g_set.enabled=i%5!=0; g_set.labels=i&1; ReleaseSRWLockExclusive(&g_lock); refreshLanguage(); Sleep(20); }
        stop=1; WaitForMultipleObjects(3,h,TRUE,INFINITE); say("lookups %d, malformed %d\n",(int)looked,(int)bad); expect(!bad,"lookups while everything changes");
        g_set=ON; refreshLanguage(); loadAll(); u32 h0=heapBlocks(); DWORD t0=GetTickCount(); const int N=400000;
        for(int i=0;i<N;i++) lookFn(&T[0],T[0].entries[i%T[0].count].id,&o); say("%d lines stored in %u ms\n",N,GetTickCount()-t0);
        static Str p; u8 e[0x18+4000]; memset(e,0,0x18); u64 uv[4]={0,0,0,(u64)e}; lookFn(&T[0],0x1478,&o); lstrcpyA((char*)e+0x18,o.s);
        t0=GetTickCount(); for(int i=0;i<N;i++) idxFn(uv,0,&p,0); say("%d dual lines shown in %u ms\n",N,GetTickCount()-t0);
        lstrcpyA((char*)e+0x18,"An ordinary interface text"); t0=GetTickCount(); for(int i=0;i<10*N;i++) idxFn(uv,0,&p,0); u32 t1=GetTickCount()-t0; t0=GetTickCount(); for(int i=0;i<10*N;i++) g_sendIndex(uv,0,&p,0); say("%d ordinary texts: %u ms, without the mod %u ms\n",10*N,t1,GetTickCount()-t0);
        for(int i=0;i<12;i++) setLines(i%3?2+i%2:NONE,i%4?3+i%3:NONE); setLines(NONE,NONE); loadAll(); u32 h1=heapBlocks();
        say("heap blocks before %u, after %u (12 belong to the test's reloaded game tables)\n",h0,h1); expect(h1<=h0+14,"no leak");
        ExitProcess(errors);
    }
    out=CreateFileW(v[2],GENERIC_WRITE,0,0,CREATE_ALWAYS,0,0);
    storeAll();   // like the game: every line is fetched once, all later changes must work on the kept text
    dump(0); g_set.enabled=0; dump(1); g_set.enabled=1; dump(6); g_set=DEFAULTS; dump(13); g_set=ON;
    { const Entry *e=findId(T[0].entries,T[0].count,0x1478); u32 k=(u32)(e-T[0].entries); show(STORED[0][k],&shown,0,"sResponseText"); say("%s\n",shown.s); expect(!lstrcmpA(shown.s,"We got boarders, Captain!"),"Precognition preview has no markup"); }
    { const Entry *e=findId(T[0].entries,T[0].count,0x1478); u32 k=(u32)(e-T[0].entries); setLines(1,0); show(STORED[0][k],&shown,0,"sResponseText"); expect(!lstrcmpA(shown.s,"Captain, wir werden geentert!"),"Precognition preview follows the top line"); }
    dump(7);                                                                                   // swapped
    g_set=ON; setLines(NONE,2); g_set.ownTop=1; parseColor("#112233",g_set.col[TOP_TEXT]); g_set.labels=0; dump(2); g_set=ON;
    setLines(2,4); dump(8); reload(); dump(9); g_set.enabled=0; dump(11); g_set.enabled=1; setLines(4,0); dump(10);   // two languages besides the game's
    T_text="de"; g_set=ON; g_set.top=0; reload(); dump(3); g_set.enabled=0; dump(12);                              // German game, English on top
    g_set=DEFAULTS; refreshLanguage(); dump(14); g_set=ON; setLines(NONE,0); dump(4); setLines(0,2); dump(5);
    g_set=DEFAULTS; reload(); expect(g_loaded[0]==NONE&&g_loaded[1]==NONE,"first start loads no other language"); dump(15); g_set.enabled=1; g_menu=1; dump(17); setLines(NONE,2); dump(16);   // nothing chosen, then switched on, then French chosen
    { g_set=DEFAULTS; g_set.enabled=1; const Entry *e=findId(T[0].entries,T[0].count,0x1478); show(STORED[0][e-T[0].entries],&shown,0,"sResponseText"); expect(!lstrcmpA(shown.s,"Captain, wir werden geentert!"),"no hint in the Precognition preview"); }
    enum { en,de,fr,es,it,pl }; int ok=1;
    #define CASE(txt,top_,bot_,x,y) T_text=txt; g_set.top=top_; g_set.bottom=bot_; ok&=picks(x,y);
    CASE("en",NONE,NONE,en,NONE) CASE("de",NONE,NONE,de,NONE) CASE("fr",NONE,NONE,fr,NONE) CASE("de",NONE,en,de,en) CASE("de",fr,NONE,fr,NONE) CASE("en",fr,it,fr,it) CASE("de",NONE,de,de,NONE) CASE("en",de,de,de,NONE)
    expect(ok&&!DEFAULTS.enabled,"first subtitle follows the game, second is off and has no assumed language");
    T_text="en"; g_set=DEFAULTS; saveSettings(); g_set=ON; loadSettings(); expect(!g_set.enabled&&g_set.top==NONE&&g_set.bottom==NONE,"nothing chosen survives saving"); DeleteFileW(g_iniPath); g_set=ON;
    StringTable t; fakeCtor(&t,"SFBGS004",".ILSTRINGS",1); u32 id=t.entries[5].id; g_nTab=0; g_loaded[0]=g_loaded[1]=-2; addTable(&t,"SFBGS004"); t.entries[5].off=0xfffffff0; expect(!storeLine(&t,id),"damaged game table ignored");
    Settings s=g_set; s.key=VK_F10; s.freezeKey='P'; s.top=3; s.bottom=NONE; s.enabled=0; s.ownTop=1; parseColor("#0A64FF",s.col[2]); g_set=s; saveSettings(); g_set=ON; loadSettings();
    char x[8]; colorText(x,g_set.col[2]); expect(g_set.key==VK_F10&&g_set.freezeKey=='P'&&g_set.top==3&&g_set.bottom==NONE&&!g_set.enabled&&g_set.ownTop&&!lstrcmpA(x,"#0A64FF"),"settings saved and read back"); DeleteFileW(g_iniPath);
    iniPut(L"Enabled","auto"); iniPut(L"FirstLanguage","auto"); iniPut(L"SecondLanguage","fr"); loadSettings(); expect(!g_set.enabled&&g_set.top==NONE&&g_set.bottom==fr,"old automatic settings are read"); DeleteFileW(g_iniPath);
    ui.igCheckbox=mCheck; ui.igCombo=mCombo; ui.igColorEdit3=mColor; ui.igText=mText; ui.igButton=mBtn; ui.igSameLine=mSame; ui.igSeparator=mSep; ui.igPushColor=mPush; ui.igPopColor=mPop;
    g_set=ON; drawPage(); say("%s\n",uiLog); g_dirty=0; g_set.enabled=0; pick(1,fr); expect(picks(en,fr)&&g_set.top==NONE&&g_set.enabled==1&&g_dirty,"menu: second language chosen, shown and marked for saving");
    pick(0,fr); expect(picks(fr,en),"menu: choosing the other line's language swaps"); uiPress="Swap first and second"; drawPage(); uiPress=""; expect(picks(en,fr),"menu: swap button");
    T_text="de"; uiPress="Reset to defaults"; drawPage(); uiPress=""; expect(picks(de,NONE)&&!g_set.enabled,"menu: reset"); g_dirty=0;
    uiLog[0]=0; pick(1,1+de); expect(picks(de,NONE)&&!g_dirty,"menu: the first subtitle's language is refused as second"); uiLog[0]=0; drawPage(); ok=count(uiLog,"already the language")==1&&count(uiLog,"Choose a language")==1&&!count(uiLog,"Swap");
    pick(1,1+en); uiLog[0]=0; drawPage(); ok&=picks(de,en)&&g_set.enabled&&!count(uiLog,"already")&&!count(uiLog,"Choose a language")&&count(uiLog,"Swap")==1; expect(ok,"menu: first choice of a second language"); T_text="en";
    uiLog[0]=0; g_set=DEFAULTS; g_set.enabled=1; g_menu=0; drawPage(); lstrcatA(uiLog,hint()); g_menu=1; ok=!count(uiLog,"ottom")&&!count(uiLog,"top")&&!count(uiLog,"Top"); g_set=ON; g_set.ownTop=1; uiLog[0]=0; drawPage(); ok&=!count(uiLog,"ottom")&&!count(uiLog,"top")&&!count(uiLog,"Top"); expect(ok,"menu speaks of first and second only");
    g_set=DEFAULTS; uiPress="Show second subtitle"; drawPage(); ok=g_set.enabled==1; drawPage(); ok&=g_set.enabled==0; uiPress=""; expect(ok,"menu: second subtitle switched on, then off");
    CloseHandle(out); ExitProcess(errors);
}
