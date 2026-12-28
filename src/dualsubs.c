// Dual Subtitles for Starfield - SFSE plugin.
// When the game loads an .ILSTRINGS (dialogue) table, the matching official tables of the one or two
// other languages in use are read from the installed .ba2 archives. The game fetches each line once, when it loads
// the dialogue record, and keeps it; so all texts are stored together then, and split, ordered and
// coloured with the current settings each time a text is sent to the user interface.
// A second key freezes the game, but leaves the subtitles on screen.
// Only a log and the settings file are written.
#include <windows.h>
#include <shlobj.h>
#include <stdarg.h>

typedef unsigned char u8; typedef unsigned short u16; typedef unsigned int u32; typedef unsigned long long u64;

// ---- minimal runtime (no CRT dependency) ----
#pragma function(memcpy, memset, memcmp)
void *memcpy(void *d, const void *s, size_t n){ void *r=d; __asm__ volatile("rep movsb":"+D"(d),"+S"(s),"+c"(n)::"memory"); return r; }
void *memset(void *d, int c, size_t n){ void *r=d; __asm__ volatile("rep stosb":"+D"(d),"+c"(n):"a"(c):"memory"); return r; }
int memcmp(const void *a, const void *b, size_t n){ const u8*x=a,*y=b; for(;n;n--,x++,y++){ if(*x!=*y) return *x-*y; __asm__ volatile(""); } return 0; }
int _fltused = 0;
static void *xalloc(size_t n){ return HeapAlloc(GetProcessHeap(), 0, n ? n : 1); }
static void xfree(void *p){ if(p) HeapFree(GetProcessHeap(), 0, p); }

// ---- SFSE interface ----
typedef struct {
    u32 dataVersion, pluginVersion; char name[256], author[256];
    u32 addressIndependence, structureIndependence, compatibleVersions[16];
    u32 seVersionRequired, reservedNonBreaking, reservedBreaking;
} SFSEPluginVersionData;
__declspec(dllexport) SFSEPluginVersionData SFSEPlugin_Version = {
    1, 16, "DualSubtitles", "DualSubtitles",
    1,  // signature scanning
    1,  // no versioned game structures (the one table used is verified at runtime)
    {0}, 0, 0, 0 };

// ---- game structures ----
typedef struct { u32 id, off; } Entry;
typedef struct { u32 count, pad; Entry *entries; u8 *data; u32 dataStart, pad2; void *stream; } StringTable;
typedef StringTable *(*CtorFn)(StringTable *, const char *, const char *, u8);
typedef void (*LookupFn)(StringTable *, u32, void *);
typedef void *(*AssignFn)(void *, const char *);     // game string = text
typedef void (*SendFn)(void *, void *, void *, u64); // UI value -> Flash member (4th: index or name)

static CtorFn g_orig; static LookupFn g_lookup; static AssignFn g_assign; static SendFn g_sendIndex, g_sendName;
static wchar_t g_dataDir[MAX_PATH*2], g_logPath[MAX_PATH*2];
static char g_lang[16] = "de";                        // language being loaded, guarded by g_loadLock
static SRWLOCK g_loadLock = SRWLOCK_INIT;             // loading; always taken before g_lock
static SRWLOCK g_lock = SRWLOCK_INIT;

__attribute__((noinline)) static void logf_(const char *fmt, ...){
    char b[1100]; va_list a; va_start(a, fmt); int n = wvsprintfA(b, fmt, a); va_end(a);
    if(!g_logPath[0]) return;
    b[n++]='\r'; b[n++]='\n';
    HANDLE f = CreateFileW(g_logPath, FILE_APPEND_DATA, FILE_SHARE_READ|FILE_SHARE_WRITE, 0, OPEN_ALWAYS, 0, 0);
    if(f == INVALID_HANDLE_VALUE) return;
    DWORD w; WriteFile(f, b, n, &w, 0); CloseHandle(f);
}

// ---- file access ----
static int readAt(HANDLE f, u64 off, void *dst, u32 n){
    LARGE_INTEGER p; p.QuadPart = off; DWORD got;
    return SetFilePointerEx(f, p, 0, FILE_BEGIN) && ReadFile(f, dst, n, &got, 0) && got == n;
}
static void joinData(wchar_t *out, const wchar_t *name){ lstrcpyW(out, g_dataDir); lstrcatW(out, name); }
static HANDLE openRead(const wchar_t *p){
    return CreateFileW(p, GENERIC_READ, FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE, 0, OPEN_EXISTING, 0, 0);
}
static int sameName(const char *a, u32 n, const char *want){
    u32 i=0;
    for(; i<n && want[i]; i++){
        char c=a[i], w=want[i];
        if(c=='\\') c='/'; if(c>='A'&&c<='Z') c+=32; if(w>='A'&&w<='Z') w+=32;
        if(c!=w) return 0;
    }
    return i==n && !want[i];
}

// Index of every *.ilstrings of all languages, over all archives. Built once.
typedef struct { char name[200]; wchar_t ba2[200]; u64 off; u32 packed, size; } Found;
static Found *g_found; static u32 g_nFound, g_capFound; static int g_indexed;

__attribute__((noinline)) static void indexArchive(const wchar_t *name, const char *suffix){
    wchar_t path[MAX_PATH*3]; joinData(path, name);
    HANDLE f = openRead(path); if(f == INVALID_HANDLE_VALUE) return;
    u8 h[24]; LARGE_INTEGER sz; u8 *names=0, *recs=0;
    if(!readAt(f,0,h,24) || memcmp(h,"BTDX",4) || memcmp(h+8,"GNRL",4) || !GetFileSizeEx(f,&sz)) goto end;
    u32 ver=*(u32*)(h+4), n=*(u32*)(h+12); u64 no=*(u64*)(h+16);
    u32 hdr = ver==2 ? 32 : ver==3 ? 36 : 24;
    if(!no || no >= (u64)sz.QuadPart || (u64)sz.QuadPart-no > 0x10000000 || n > 0x4000000/36*4) goto end;
    u32 nl=(u32)(sz.QuadPart-no), sl=lstrlenA(suffix);
    names=xalloc(nl); if(!names || !readAt(f,no,names,nl)) goto end;
    u32 p=0;
    for(u32 i=0; i<n && p+2<=nl; i++){
        u32 l=*(u16*)(names+p); p+=2; if(p+l>nl) break;
        if(l>sl && l<200 && sameName((char*)names+p+l-sl, sl, suffix)){
            if(!recs){ recs=xalloc((size_t)n*36); if(!recs || !readAt(f,hdr,recs,n*36)) goto end; }
            if(g_nFound==g_capFound){
                u32 c=g_capFound? g_capFound*2:64; Found *q=xalloc(c*sizeof(Found)); if(!q) goto end;
                if(g_found) memcpy(q,g_found,g_nFound*sizeof(Found)); xfree(g_found); g_found=q; g_capFound=c;
            }
            Found *q=&g_found[g_nFound++]; memset(q,0,sizeof *q);
            memcpy(q->name,names+p,l); lstrcpynW(q->ba2,name,200);
            u8 *r=recs+(size_t)i*36; q->off=*(u64*)(r+16); q->packed=*(u32*)(r+24); q->size=*(u32*)(r+28);
        }
        p+=l;
    }
end: xfree(names); xfree(recs); CloseHandle(f);
}
__attribute__((noinline)) static void buildIndex(void){
    wchar_t pat[MAX_PATH*3]; joinData(pat, L"*.ba2");
    WIN32_FIND_DATAW fd; HANDLE h=FindFirstFileW(pat,&fd);
    if(h!=INVALID_HANDLE_VALUE){ do indexArchive(fd.cFileName,".ilstrings"); while(FindNextFileW(h,&fd)); FindClose(h); }
    logf_("Found %u dialogue tables in the game archives (all languages)", g_nFound);
}

// Returns the raw table in language g_lang for a plugin name, loose file first.
__attribute__((noinline)) static u8 *loadSecond(const char *plugin, u32 *size){
    char base[160]; lstrcpynA(base, plugin, 160);
    for(int i=lstrlenA(base); i--;) if(base[i]=='.'){ base[i]=0; break; }   // same as the game: cut at the last dot
    char rel[220]; wsprintfA(rel, "strings/%s_%s.ilstrings", base, g_lang);
    wchar_t wrel[220], path[MAX_PATH*3]; MultiByteToWideChar(CP_ACP,0,rel,-1,wrel,220); joinData(path,wrel);
    HANDLE f=openRead(path); u64 off=0; u32 n=0;
    if(f!=INVALID_HANDLE_VALUE){ LARGE_INTEGER s; if(GetFileSizeEx(f,&s) && s.QuadPart<0x20000000) n=(u32)s.QuadPart; }
    else {
        if(!g_indexed){ buildIndex(); g_indexed=1; }
        for(u32 i=g_nFound; i-- && f==INVALID_HANDLE_VALUE;){
            Found *q=&g_found[i];
            if(!sameName(q->name,lstrlenA(q->name),rel)) continue;
            if(q->packed){ logf_("%s: compressed archive entry, skipped", rel); continue; }
            joinData(path,q->ba2); f=openRead(path); off=q->off; n=q->size;
        }
    }
    if(f==INVALID_HANDLE_VALUE) return 0;
    u8 *d = n>=8 && n<0x20000000 ? xalloc(n) : 0;
    if(d && !readAt(f,off,d,n)){ xfree(d); d=0; }
    CloseHandle(f); *size=n; return d;
}

// ---- tables ----
static const Entry *findId(const Entry *e, u32 n, u32 id){
    u32 a=0,b=n; while(a<b){ u32 m=a+(b-a)/2; if(e[m].id<id) a=m+1; else b=m; }
    return a<n && e[a].id==id ? &e[a] : 0;
}
static u32 trimmed(const u8 *s, u32 n){ while(n && !s[n-1]) n--; return n; }

static void sortEntries(Entry *e, u32 n, Entry *tmp){ // merge sort; official tables are already ordered
    for(u32 w=1; w<n; w*=2){
        for(u32 i=0;i<n;i+=2*w){ u32 a=i,m=min(i+w,n),b=m,z=min(i+2*w,n),k=i;
            while(a<m||b<z) tmp[k++] = (b>=z || (a<m && e[a].id<=e[b].id)) ? e[a++] : e[b++]; }
        memcpy(e,tmp,(size_t)n*sizeof(Entry));
    }
}

// ---- settings ----
typedef struct { int enabled, top, bottom, key, freezeKey, labels, ownTop; float col[4][3]; } Settings; // top, bottom: language or NONE
#define NONE -1   // not chosen: the first subtitle follows the game, the second has no language
enum { TOP_NAME, TOP_TEXT, BOT_NAME, BOT_TEXT };
static const char *const LANGS[]={"en","de","fr","es","it","pl","ptbr","ja","zhhans"};
static const char *const LANG_TAG[]={"EN","DE","FR","ES","IT","PL","PT","JA","ZH"};
static const char *const LANG_NAME[]={"English","German","French","Spanish","Italian","Polish","Portuguese (Brazil)","Japanese","Chinese (Simplified)"};
#define NLANG 9
static const Settings DEFAULTS={0,NONE,NONE,'J','U',1,0,{{0.878f,0.627f,0.251f},{0.827f,0.827f,0.827f},{0.353f,0.663f,1.0f},{0.353f,0.663f,1.0f}}};
static Settings g_set;                      // guarded by g_lock
static volatile LONG g_dirty, g_capture;
static wchar_t g_iniPath[MAX_PATH*2];
static const wchar_t *const COLKEY[]={L"FirstNameColor",L"FirstTextColor",L"SecondNameColor",L"SecondTextColor"};

static int langIndex(const char *s){ for(int i=0;i<NLANG;i++) if(!lstrcmpiA(s,LANGS[i])) return i; return -1; }
static int byteOf(float f){ int v=(int)(f*255.0f+0.5f); return v<0?0:v>255?255:v; }
static void colorText(char *o, const float *c){ wsprintfA(o,"#%02X%02X%02X",byteOf(c[0]),byteOf(c[1]),byteOf(c[2])); }
static int parseColor(const char *s, float *c){
    u32 v=0; int n=0; if(*s++!='#') return 0;
    for(;*s;s++,n++){ char h=*s|32; int d=*s>='0'&&*s<='9'?*s-'0':h>='a'&&h<='f'?h-'a'+10:-1; if(d<0||n>5) return 0; v=v<<4|(u32)d; }
    if(n!=6) return 0;
    c[0]=(float)(v>>16)/255.0f; c[1]=(float)(v>>8&255)/255.0f; c[2]=(float)(v&255)/255.0f; return 1;
}
static int parseKey(const char *k){        // A-Z, 0-9, F1-F24; anything else = no key
    char c=k[0]; if(c>='a'&&c<='z') c-=32;
    if(c && !k[1] && ((c>='A'&&c<='Z')||(c>='0'&&c<='9'))) return c;
    if(c=='F'){ int n=0; for(k++;*k>='0'&&*k<='9'&&n<100;k++) n=n*10+*k-'0'; if(!*k&&n>=1&&n<=24) return VK_F1+n-1; }
    return 0;
}
static void keyText(char *o, int k){
    if(k>=VK_F1&&k<=VK_F1+23) wsprintfA(o,"F%d",k-VK_F1+1); else if(k){ o[0]=(char)k; o[1]=0; } else lstrcpyA(o,"None");
}
static void iniGet(const wchar_t *key, char *out, int n){
    wchar_t w[64]; GetPrivateProfileStringW(L"General",key,L"",w,64,g_iniPath);
    int i=0; for(;w[i]&&i<n-1;i++) out[i]=w[i]<128?(char)w[i]:'?'; out[i]=0;
}
static void iniPut(const wchar_t *key, const char *v){
    wchar_t w[64]; int i=0; for(;v[i]&&i<63;i++) w[i]=v[i]; w[i]=0; WritePrivateProfileStringW(L"General",key,w,g_iniPath);
}
__attribute__((noinline)) static void loadSettings(void){
    Settings s=DEFAULTS; char b[64];
    iniGet(L"Enabled",b,64); s.enabled = b[0]=='1';
    iniGet(L"FirstLanguage",b,64); if(b[0]) s.top=langIndex(b);                   // anything but a language = not chosen
    iniGet(L"SecondLanguage",b,64); if(b[0]) s.bottom=langIndex(b);
    iniGet(L"ToggleKey",b,64); if(b[0]) s.key=parseKey(b);
    iniGet(L"FreezeKey",b,64); if(b[0]) s.freezeKey=parseKey(b);
    if(s.freezeKey==s.key) s.freezeKey=0;
    iniGet(L"ShowNames",b,64); if(b[0]) s.labels=b[0]!='0';
    iniGet(L"UseFirstTextColor",b,64); if(b[0]) s.ownTop=b[0]!='0';
    for(int i=0;i<4;i++){ iniGet(COLKEY[i],b,64); parseColor(b,s.col[i]); }
    g_set=s;
}
__attribute__((noinline)) static void saveSettings(void){
    AcquireSRWLockShared(&g_lock); Settings s=g_set; ReleaseSRWLockShared(&g_lock); char b[64];
    iniPut(L"Enabled",s.enabled?"1":"0"); iniPut(L"FirstLanguage",s.top<0?"":LANGS[s.top]); iniPut(L"SecondLanguage",s.bottom<0?"":LANGS[s.bottom]);
    keyText(b,s.key); iniPut(L"ToggleKey",b); keyText(b,s.freezeKey); iniPut(L"FreezeKey",b); iniPut(L"ShowNames",s.labels?"1":"0"); iniPut(L"UseFirstTextColor",s.ownTop?"1":"0");
    for(int i=0;i<4;i++){ colorText(b,s.col[i]); iniPut(COLKEY[i],b); }
}

// ---- the game's own subtitle language ----
// A game setting is {vtable, value, default, name}; it is found through its name. When an ini file changes a text setting,
// the game gives it a new copy of its name that starts with a capital S ("SLanguage:General").
static char **g_textLang; static int g_settingsFound;
static int section(u8 *mod, const char *name, u8 **p, size_t *n){
    IMAGE_NT_HEADERS64 *nt=(void*)(mod+((IMAGE_DOS_HEADER*)mod)->e_lfanew); IMAGE_SECTION_HEADER *s=IMAGE_FIRST_SECTION(nt);
    for(int i=0;i<nt->FileHeader.NumberOfSections;i++,s++) if(!memcmp(s->Name,name,lstrlenA(name)+1)){ *p=mod+s->VirtualAddress; *n=s->Misc.VirtualSize; return 1; }
    return 0;
}
static void *findSetting(u8 *mod, const char *name){
    u8 *r,*d; size_t rn,dn; u32 l=lstrlenA(name)+1; u8 *str=0;
    if(!section(mod,".rdata",&r,&rn)||!section(mod,".data",&d,&dn)) return 0;
    for(size_t i=1;i+l<=rn;i++) if(r[i]==(u8)name[0] && !r[i-1] && !memcmp(r+i,name,l)){ str=r+i; break; }
    if(!str) return 0;
    for(size_t i=0x18;i+8<=dn;i+=8) if(*(u8**)(d+i)==str) return d+i-0x10;
    #define IN_RDATA(p) ((p)>=r&&(p)<r+rn)
    if(name[0]=='s'&&l<=64) for(size_t i=0x18;i+8<=dn;i+=8){
        u8 **q=(u8**)(d+i-0x18); char b[64]; SIZE_T got; if(!IN_RDATA(q[0])||!IN_RDATA(q[2])||!q[1]||!q[3]||IN_RDATA(q[3])) continue;
        if(ReadProcessMemory(GetCurrentProcess(),q[3],b,l,&got)&&got==l&&b[0]=='S'&&!memcmp(b+1,name+1,l-1)) return q+1;
    }
    return 0;
}
static int textLang(void){ int i = g_textLang && *g_textLang ? langIndex(*g_textLang) : 0; return i<0?0:i; }
__attribute__((noinline)) static void findGameSettings(void){
    if(g_settingsFound) return; g_settingsFound=1;
    g_textLang=findSetting((u8*)GetModuleHandleW(0),"sLanguage:General");
    if(g_textLang) logf_("The game's subtitles are in %s", LANG_NAME[textLang()]); else logf_("The game's language setting was not found, assuming English");
}
// The two languages to show. The second is NONE when it was not chosen or is the same as the first.
static void pickLines(const Settings *s, int *top, int *bottom){
    *top = s->top>=0 ? s->top : textLang(); *bottom = s->bottom!=*top ? s->bottom : NONE;
}
// The languages to load besides the game's own text (NONE = nothing to load).
static void neededLangs(const Settings *s, int *w){
    int t=textLang(), a, b; pickLines(s,&a,&b); w[0] = a!=t ? a : b; w[1] = a!=t&&b!=t ? b : NONE;
}

// ---- tables of the other languages ----
typedef struct { u8 *raw; u32 n, len; int lang; } Second;     // raw = the file: count, size, entries, texts
static Entry *entriesOf(const Second *s){ return (Entry*)(s->raw+8); }
typedef struct { StringTable *t; char plugin[160]; u64 room; Second s[2]; } Table;
static Table g_tab[256]; static u32 g_nTab;      // guarded by g_lock
static int g_loaded[2]={-2,-2};                   // languages held in g_tab, guarded by g_loadLock

static void freeSecond(Second *s){ xfree(s->raw); memset(s,0,sizeof *s); }
static Second readSecond(const char *plugin, int lang){ // caller holds g_loadLock
    Second s; memset(&s,0,sizeof s); s.lang=lang; if(lang<0) return s;
    lstrcpyA(g_lang,LANGS[lang]); u32 sz=0; s.raw=loadSecond(plugin,&sz); if(!s.raw) return s;
    s.n=*(u32*)s.raw; u64 start=8+(u64)s.n*8;
    if(start>sz||!s.n){ if(s.n) logf_("%s: damaged table", plugin); freeSecond(&s); return s; }
    s.len=(u32)(sz-start); Entry *e=entriesOf(&s);
    for(u32 i=1;i<s.n;i++) if(e[i].id<e[i-1].id){
        Entry *tmp=xalloc((size_t)s.n*8); if(!tmp){ freeSecond(&s); return s; }
        sortEntries(e,s.n,tmp); xfree(tmp); break;
    }
    return s;
}
static u64 readable(const u8 *p){  // bytes that can be read from p onwards
    const u8 *q=p; MEMORY_BASIC_INFORMATION mi;
    while((u64)(q-p)<0x40000000 && VirtualQuery(q,&mi,sizeof mi) && mi.State==MEM_COMMIT && !(mi.Protect&(PAGE_NOACCESS|PAGE_GUARD)))
        q=(u8*)mi.BaseAddress+mi.RegionSize;
    return q-p;
}
__attribute__((noinline)) static void addTable(StringTable *t, const char *plugin){
    if(!t->count||!t->entries||!t->data) return;
    AcquireSRWLockExclusive(&g_loadLock);
    findGameSettings();
    if(g_loaded[0]==-2) neededLangs(&g_set,g_loaded);
    Second s[2]={readSecond(plugin,g_loaded[0]),readSecond(plugin,g_loaded[1])}; u64 room=readable(t->data);
    AcquireSRWLockExclusive(&g_lock);
    u32 k=0; while(k<g_nTab&&g_tab[k].t!=t) k++;
    Second old[2]={s[0],s[1]};
    if(k<256){
        if(k==g_nTab){ g_nTab++; memset(old,0,sizeof old); } else memcpy(old,g_tab[k].s,sizeof old);
        g_tab[k].t=t; g_tab[k].room=room; memcpy(g_tab[k].s,s,sizeof s); lstrcpynA(g_tab[k].plugin,plugin,160);
    }
    ReleaseSRWLockExclusive(&g_lock); freeSecond(&old[0]); freeSecond(&old[1]);
    if(k<256) for(int i=0;i<2;i++) if(g_loaded[i]>=0) logf_("%s: %u lines, %u in %s", plugin, t->count, s[i].n, LANG_NAME[g_loaded[i]]);
    ReleaseSRWLockExclusive(&g_loadLock);
}
static void refreshLanguage(void){ // background thread: follow the settings
    AcquireSRWLockExclusive(&g_loadLock);
    AcquireSRWLockShared(&g_lock); Settings set=g_set; u32 n=g_nTab; ReleaseSRWLockShared(&g_lock);
    if(g_loaded[0]!=-2){
        int w[2]; neededLangs(&set,w);
        if(w[0]==g_loaded[1]||w[1]==g_loaded[0]){ int x=w[0]; w[0]=w[1]; w[1]=x; }    // keep what is already loaded in its place
        for(int j=0;j<2;j++) if(w[j]!=g_loaded[j]){
            g_loaded[j]=w[j];
            for(u32 i=0;i<n;i++){
                Second s=readSecond(g_tab[i].plugin,w[j]), old;
                AcquireSRWLockExclusive(&g_lock); old=g_tab[i].s[j]; g_tab[i].s[j]=s; ReleaseSRWLockExclusive(&g_lock); freeSecond(&old);
            }
            if(w[j]>=0) logf_("Loaded %s", LANG_NAME[w[j]]);
        }
    }
    ReleaseSRWLockExclusive(&g_loadLock);
}

// ---- building a line ----
static u8 *put(u8 *o, const void *p, u32 n){ memcpy(o,p,n); return o+n; }
static u8 *puts_(u8 *o, const char *s){ return put(o,s,lstrlenA(s)); }
static u8 *putLine(u8 *o, const Settings *s, int bottom, int lang, const u8 *txt, u32 n){
    char c[2][8]; colorText(c[0],s->col[bottom?BOT_NAME:TOP_NAME]); colorText(c[1],s->col[bottom?BOT_TEXT:TOP_TEXT]);
    if(s->labels){ o=puts_(o,"<font color='"); o=puts_(o,c[0]); o=puts_(o,"'>["); o=puts_(o,LANG_TAG[lang]); o=puts_(o,"]</font> "); }
    int own = bottom||s->ownTop;
    if(own){ o=puts_(o,"<font color='"); o=puts_(o,c[1]); o=puts_(o,"'>"); }
    o=put(o,txt,n); if(own) o=puts_(o,"</font>");
    return o;
}
// Stored form: game text, then for one or two other languages: MARK, table (2 hex), id (8 hex), language (1 digit),
// "'>", text, "</font>". While no other language is in use there is one such part without text, so that a language chosen
// later can still be looked up.
// Unknown attributes are ignored, so even a text that is shown without passing renderLine stays readable.
#define MARK "<br><font color='#5AA9FF' ds='"
#define MARKLEN 30
static const char *findMark(const char *s){
    for(;*s;s++) if(*s=='<' && s[1]=='b'){ int i=2; while(i<MARKLEN&&s[i]==MARK[i]) i++; if(i==MARKLEN) return s; }
    return 0;
}
static int hexVal(const char *s, int n, u32 *v){
    *v=0; while(n--){ char c=*s++; int d=c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:-1; if(d<0) return 0; *v=*v<<4|(u32)d; } return 1;
}
static const u8 *secondText(const Second *s, u32 id, u32 *n){
    const Entry *b=s->raw?findId(entriesOf(s),s->n,id):0; if(!b||(u64)b->off+4>s->len) return 0;
    const u8 *t=s->raw+8+(size_t)s->n*8+b->off; u32 l=*(u32*)t;
    if((u64)b->off+4+l>s->len||l>0x100000) return 0;
    *n=trimmed(t+4,l); return t+4;
}
// All texts of one line in the stored form, or 0 when there is nothing to add to the game's text.
__attribute__((noinline)) static char *storeLine(StringTable *t, u32 id){
    u8 *out=0; AcquireSRWLockShared(&g_lock);
    u32 k=0; while(k<g_nTab&&g_tab[k].t!=t) k++;
    if(k==g_nTab||!t->data) goto end;
    const Entry *a=findId(t->entries,t->count,id); if(!a||(u64)a->off+4>g_tab[k].room) goto end;
    const u8 *ta=t->data+a->off, *tb[2]; u32 la=*(u32*)ta, lb[2]={0,0}; if((u64)a->off+4+la>g_tab[k].room||la>0x100000) goto end;
    ta+=4; la=trimmed(ta,la); if(!la) goto end;
    int differs=0;
    for(int i=0;i<2;i++){ tb[i]=secondText(&g_tab[k].s[i],id,&lb[i]); if(!tb[i]) lb[i]=0; differs|=lb[i]&&(lb[i]!=la||memcmp(ta,tb[i],la)); }
    int bare=g_tab[k].s[0].lang<0&&g_tab[k].s[1].lang<0; if(!differs&&!bare) goto end;
    out=xalloc((size_t)la+lb[0]+lb[1]+128); if(!out) goto end;
    u8 *o=put(out,ta,la);
    for(int i=0;i<2;i++) if(lb[i]){ char h[24]; wsprintfA(h,"%02x%08x%d'>",k,id,g_tab[k].s[i].lang); o=puts_(o,MARK); o=puts_(o,h); o=put(o,tb[i],lb[i]); o=puts_(o,"</font>"); }
    if(bare){ char h[24]; wsprintfA(h,"%02x%08x%d'>",k,id,textLang()); o=puts_(o,MARK); o=puts_(o,h); o=puts_(o,"</font>"); }
    *o=0;
end: ReleaseSRWLockShared(&g_lock); return (char*)out;
}
static int g_menu;                                // the settings page exists
static const char *hint(void){ return g_menu ? "Choose the second subtitle's language: F1, Dual Subtitles" : "Choose the second subtitle's language: SecondLanguage in DualSubtitles.ini"; }
typedef struct { const u8 *p; u32 n; int lang; } Text;
// Text to show for a stored line, with the settings of this moment. "extra" bytes are left free in front.
// plain = the field cannot show colours: top line only.
__attribute__((noinline)) static char *renderLine(const char *s, const char *m, int plain, u32 extra){
    Text have[3]={{(const u8*)s,(u32)(m-s),textLang()}}, line[2]; int nh=1, want[2]; u32 k=0,id=0; char *buf=0;
    while(m&&nh<3){
        const char *h=m+MARKLEN; if(lstrlenA(h)<13+7||!hexVal(h,2,&k)||!hexVal(h+2,8,&id)||h[10]<'0'||h[10]>='0'+NLANG||h[11]!='\''||h[12]!='>') return 0;
        const char *b=h+13, *next=findMark(b); u32 n=next?(u32)(next-b):(u32)lstrlenA(b);
        if(n>=7&&!memcmp(b+n-7,"</font>",7)) n-=7;
        if(n) have[nh++]=(Text){(const u8*)b,n,h[10]-'0'}; m=next;
    }
    AcquireSRWLockShared(&g_lock);
    pickLines(&g_set,&want[0],&want[1]); memset(line,0,sizeof line);
    for(int i=0;i<2&&want[i]>=0;i++){
        for(int j=0;j<nh;j++) if(have[j].lang==want[i]){ line[i]=have[j]; break; }
        if(!line[i].p && k<g_nTab) for(int j=0;j<2;j++) if(g_tab[k].s[j].lang==want[i]){  // chosen after this line was stored
            u32 n; const u8 *t=secondText(&g_tab[k].s[j],id,&n); int tag=0; if(!t||!n) continue;
            for(u32 q=0;q<n;q++) tag|=t[q]=='<';                                       // names in <...> are filled in only while loading
            if(!tag) line[i]=(Text){t,n,want[i]};
        }
    }
    for(int i=0;i<2&&want[i]>=0;i++) if(!line[i].p) for(int j=0;j<nh;j++)                              // not available: another stored language
        if(have[j].lang!=want[!i]&&(!line[!i].p||have[j].lang!=line[!i].lang)){ line[i]=have[j]; break; }
    if(!line[0].p){ line[0]=line[1]; line[1].p=0; }
    if(line[0].p) buf=xalloc((size_t)extra+line[0].n+line[1].n+256);
    if(buf){
        u8 *o=(u8*)buf+extra; const Text *a=&line[0], *b=&line[1];
        if(g_set.enabled&&!plain&&want[1]<0){ // switched on without a language: say what to do
            char c[8]; colorText(c,g_set.col[BOT_TEXT]); o=put(o,a->p,a->n); o=puts_(o,"<br><font color='"); o=puts_(o,c); o=puts_(o,"'>"); o=puts_(o,hint()); o=puts_(o,"</font>");
        }
        else if(!g_set.enabled||plain||!b->p||(a->n==b->n&&!memcmp(a->p,b->p,a->n))) o=put(o,a->p,a->n);
        else { o=putLine(o,&g_set,0,a->lang,a->p,a->n); o=puts_(o,"<br>"); o=putLine(o,&g_set,1,b->lang,b->p,b->n); }
        *o=0;
    }
    ReleaseSRWLockShared(&g_lock); return buf;
}

static StringTable *hookCtor(StringTable *t, const char *plugin, const char *ext, u8 inMemory){
    int il = ext && !lstrcmpiA(ext, ".ILSTRINGS");
    StringTable *r = g_orig(t, plugin, ext, il ? 1 : inMemory);  // dialogue must be fully in memory
    if(il && r && plugin) addTable(r, plugin);
    return r;
}
static void hookLookup(StringTable *t, u32 id, void *out){
    g_lookup(t,id,out);
    char *s = id ? storeLine(t,id) : 0;
    if(s){ g_assign(out,s); xfree(s); }
}
// A UI value is {vtable, parent, changed, game string at +0x18}. A game string is {.., next +8, .., flags +0x14,
// text +0x18}; flag 2 means "see next". SIG_SEND checks all of these offsets.
static const char *gameText(const u8 *e){ while(e&&(*(u32*)(e+0x14)&2)) e=*(u8**)(e+8); return e?(const char*)e+0x18:0; }
// Runs for every text of the user interface, so an ordinary one is only searched for the mark and passed on.
static void sendText(SendFn orig, void *self, void *a, void *obj, u64 where, const char *field){
    const char *s=gameText(*(u8**)((u8*)self+0x18)), *m=s?findMark(s):0;
    char *e=m?renderLine(s,m,field&&!lstrcmpA(field,"sResponseText"),0x18):0;             // Precognition preview: no colours
    if(!e){ orig(self,a,obj,where); return; }
    static volatile LONG once; if(!InterlockedExchange(&once,1)) logf_("First dual line sent to the screen");
    memset(e,0,0x18); u64 copy[4]; memcpy(copy,self,sizeof copy); copy[3]=(u64)e;   // our own text in place of the stored one
    orig(copy,a,obj,where);                                                         // copies it before returning
    xfree(e);
}
static void hookSendIndex(void *self, void *a, void *obj, u64 index){ sendText(g_sendIndex,self,a,obj,index,0); }
static void hookSendName(void *self, void *a, void *obj, u64 name){ sendText(g_sendName,self,a,obj,name,(const char*)name); }

// ---- hook installation ----
#define X 0x100
static const u16 SIG_CTOR[]={0x48,0x89,0x5c,0x24,0x10,0x44,0x88,0x4c,0x24,0x20,0x48,0x89,0x4c,0x24,0x08,0x55,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57,0x48,0x8d,0xac,0x24,X,X,X,X,0x48,0x81,0xec,X,X,X,X};
static const u16 SIG_DATA[]={0x49,0x89,0x5c,0x24,0x10,0xeb,0x08,0x48,0x8b,0xcb,0xe8,X,X,X,X};   // stores the text block at +0x10
static const u16 SIG_LOOKUP[]={0x48,0x89,0x5c,0x24,0x08,0x89,0x54,0x24,0x10,0x55,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57,0x48,0x8b,0xec,0x48,0x83,0xec,X,0x49,0x8b,0xf0,0x8b,0xda,0x4c,0x8b,0xf9};
static const u16 SIG_ASSIGN[]={0x83,0x3a,0x01,0x76,X,0x48,0x83,0xc2,0x04,0x48,0x8b,0xce,0xe8,X,X,X,X}; // length > 1: assign(out, text + 4)
#define SIG_SEND(x) {0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x48,0x8b,0x51,0x18,x,0x8b,0xd9,0x49,0x8b,0xf8,0x48,0x85,0xd2,0x74,X,0x8b,0x42,0x14,0xd1,0xe8,0xa8,0x01,0x74,X,0x48,0x8b,0x4a,0x08,0xe8,X,X,X,X,0xeb,X,0x48,0x8d,0x42,0x18}
static const u16 SIG_SENDINDEX[]=SIG_SEND(0x41), SIG_SENDNAME[]=SIG_SEND(0x49);
#define LEN(a) (sizeof(a)/sizeof(a[0]))
typedef struct { u8 *ctor, *look, *index, *name; } Places;
static u8 *scan(u8 *p, size_t n, const u16 *s, size_t l){ // unique match only
    u8 *hit=0;
    for(size_t i=0;i+l<=n;i++){
        if(p[i]!=s[0]) continue;
        size_t k=1; while(k<l && (s[k]==X || p[i+k]==s[k])) k++;
        if(k==l){ if(hit) return 0; hit=p+i; }
    }
    return hit;
}
static int locate(u8 *mod, Places *at){
    u8 *t; size_t n; if(!section(mod,".text",&t,&n)) return 0;
    u8 *c=scan(t,n,SIG_CTOR,LEN(SIG_CTOR)), *l=scan(t,n,SIG_LOOKUP,LEN(SIG_LOOKUP)); if(!c||!l) return 0;
    u8 *a=scan(l,0x360,SIG_ASSIGN,LEN(SIG_ASSIGN)); if(!a||!scan(c,0x460,SIG_DATA,LEN(SIG_DATA))) return 0;
    g_assign=(AssignFn)(a+17+*(int*)(a+13)); at->ctor=c; at->look=l;
    at->index=scan(t,n,SIG_SENDINDEX,LEN(SIG_SENDINDEX)); at->name=scan(t,n,SIG_SENDNAME,LEN(SIG_SENDNAME)); return at->index&&at->name;
}
static void absJmp(u8 *at, void *to){ at[0]=0xff; at[1]=0x25; *(u32*)(at+2)=0; *(u64*)(at+6)=(u64)to; }
static void *hook(u8 *fn, u32 n, void *to){ // n >= 14 bytes of whole, position-independent instructions
    u8 *tr=VirtualAlloc(0,64,MEM_COMMIT|MEM_RESERVE,PAGE_EXECUTE_READWRITE); if(!tr) return 0;
    memcpy(tr,fn,n); absJmp(tr+n,fn+n);
    DWORD old; if(!VirtualProtect(fn,n,PAGE_EXECUTE_READWRITE,&old)) return 0;
    absJmp(fn,to); for(u32 i=14;i<n;i++) fn[i]=0x90;
    VirtualProtect(fn,n,old,&old); FlushInstructionCache(GetCurrentProcess(),fn,n);
    return tr;
}
static int install(const Places *p){
    // The display hooks come first: without them nothing may be stored.
    g_sendIndex=(SendFn)hook(p->index,14,hookSendIndex); if(!g_sendIndex) return 0;
    g_sendName=(SendFn)hook(p->name,14,hookSendName); if(!g_sendName) return 0;
    g_lookup=(LookupFn)hook(p->look,14,hookLookup); if(!g_lookup) return 0;
    g_orig=(CtorFn)hook(p->ctor,15,hookCtor); return g_orig!=0;
}

// ---- freezing the game ----
// The game counts the menus that pause it. Its own function for that is called under the console's name, so world, voices,
// lips, scenes and script timers stop and continue exactly as with the console. One thing differs: during such a pause the
// game's subtitle update removes every line whose speaker is not part of a conversation menu. It is not run while frozen.
static const u16 SIG_PAUSE[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x48,0x89,0x7c,0x24,0x18,0x41,0x56,0x48,0x81,0xec,0x80,0,0,0,0x4c,0x8b,0xf2,0x48,0x8b,0xf9,0x8b,0xb1,X,X,0,0,0x8d,0x46,0xff,0x44,0x8d,0x4e,0x01,0x45,0x84,0xc0,0x44,0x0f,0x44,0xc8,0x44,0x89,0x89,X,X,0,0};
static const u16 SIG_SUBS[]={0x40,0x55,0x53,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57,0x48,0x8b,0xec,0x48,0x83,0xec,0x78,0x4c,0x8b,0xf9,0x65,0x48,0x8b,0x04,0x25,0x58,0,0,0,0x4c,0x8b,0x28,0x41,0xbe,0xbc,0,0,0,0x43,0x0f,0xb6,0x0c,0x2e};   // subtitle update, once per frame
static const u16 SIG_MENUPAUSED[]={0x48,0x8b,0x05,X,X,X,X,0x80,0xb8,0x48,0x04,0,0,0};   // how it asks whether a menu pauses the game
static const u16 SIG_UI[]={0x48,0x8b,0x05,X,X,X,X,0x48,0x8b,0xfa,0x83,0xb8,X,X,0,0,0,0x77};       // reads the counter through the UI pointer
static const u16 SIG_ISOPEN[]={0x4c,0x8b,0xdc,0x49,0x89,0x5b,0x08,0x49,0x89,0x73,0x10,0x57,0x41,0x56,0x41,0x57,0x48,0x83,0xec,0x40,0x48,0x8b,0xfa,0x4c,0x8b,0xf9,0xc5,0xf9,0xef,0xc0,0xc5,0xf8,0x11,0x44,0x24,0x20,0x45,0x33,0xf6,0x4d,0x89,0x73,0xc8,0x4d,0x89,0x73,0xd0,0x48,0x8d,0x05,X,X,X,X,0x49,0x89,0x43,0xd8,0x49,0x8d,0x43,0xc8,0x49,0x89,0x43,0xe0,0xbb,0xff,0xff,0xff,0xff};
typedef void (*TickFn)(void *self); typedef void (*PauseFn)(void *ui, void *name, u64 on); typedef u8 (*IsOpenFn)(void *ui, void *name);
#define MENUPAUSED 0x448    // set at the start of each frame from the counter
static struct { u8 **main, **ui, *subsAt; PauseFn pause; IsOpenFn isOpen; TickFn subs; u32 counter; void (*addTask)(void *); } g_frz;    // addTask set = available
static volatile LONG g_wantFrozen, g_frozen;
static u8 **target(u8 *p){ return (u8**)(p+7+*(int*)(p+3)); }       // variable read by a 7-byte "mov reg,[rip+x]"
static int locateFreeze(u8 *mod){
    u8 *t; size_t n; if(!section(mod,".text",&t,&n)) return 0;
    u8 *p=scan(t,n,SIG_PAUSE,LEN(SIG_PAUSE)), *u=scan(t,n,SIG_UI,LEN(SIG_UI)), *o=scan(t,n,SIG_ISOPEN,LEN(SIG_ISOPEN)), *b=scan(t,n,SIG_SUBS,LEN(SIG_SUBS)), *g;
    if(!p||!u||!o||!b||!(g=scan(b,0x100,SIG_MENUPAUSED,LEN(SIG_MENUPAUSED)))||*(u32*)(p+32)!=*(u32*)(u+12)||*(u32*)(p+32)!=*(u32*)(p+53)) return 0;
    g_frz.main=target(g); g_frz.ui=target(u); g_frz.counter=*(u32*)(u+12);
    g_frz.pause=(PauseFn)p; g_frz.isOpen=(IsOpenFn)o; g_frz.subsAt=b; return 1;
}
static LONG menuPauses(void){ u8 *ui=*g_frz.ui; return ui ? *(volatile LONG*)(ui+g_frz.counter) : 0; }
static void hookSubs(void *self){ // main thread
    static int hold; if(g_frozen){ hold=1; return; }
    if(hold){ u8 *game=*g_frz.main; if(game&&game[MENUPAUSED]&&menuPauses()<=0) return; hold=0; }     // the byte stays set until the next frame begins
    g_frz.subs(self);
}
static int hookFreeze(void){ g_frz.subs=(TickFn)hook(g_frz.subsAt,16,hookSubs); return g_frz.subs!=0; }
static void applyFreeze(void *self){ // main thread
    (void)self; LONG want=g_wantFrozen; u8 *ui=*g_frz.ui; if(want==g_frozen) return;
    if(!ui){ InterlockedExchange(&g_wantFrozen,g_frozen); return; }
    static u64 name[5]; static const char *const NAMES[]={"Console","MainMenu","LoadingMenu","ChargenMenu","TextInputMenu"};
    if(!name[0]) for(int i=0;i<5;i++) g_assign(&name[i],NAMES[i]);
    if(want){
        const char *why=menuPauses()>0?"a menu":0; for(int i=1;i<5&&!why;i++) if(g_frz.isOpen(ui,&name[i])) why=NAMES[i];     // already paused, or text is being typed
        if(why){ static int told; if(told++<20) logf_("Freeze key ignored: %s is open",why); InterlockedCompareExchange(&g_wantFrozen,0,1); return; }
        g_frz.pause(ui,&name[0],1); InterlockedExchange(&g_frozen,1);
    } else {
        if(menuPauses()>0) g_frz.pause(ui,&name[0],0);
        InterlockedExchange(&g_frozen,0);
    }
}
static void taskDone(void *self){ (void)self; }
static void *const TASK_VT[]={(void*)applyFreeze,(void*)taskDone}; static struct { void *const *vt; } g_task={TASK_VT};
static void setFrozen(int on){ if(!g_frz.addTask) return; InterlockedExchange(&g_wantFrozen,on); g_frz.addTask(&g_task); }
static void watchFreeze(void){ // let go as soon as another menu pauses the game too, or the game itself ended the pause
    if(g_frozen && g_wantFrozen && menuPauses()!=1) setFrozen(0);
}

// ---- in-game settings page (SFSE Menu Framework, optional) ----
typedef struct { float x,y; } Vec2; typedef struct { float x,y,z,w; } Vec4;
typedef void (*DrawFn)(void);
static struct {
    void (*AddSectionItem)(const char*, DrawFn);
    BOOLEAN (*igCheckbox)(const char*, u8*); BOOLEAN (*igCombo)(const char*, int*, const char *const[], int, int);
    BOOLEAN (*igColorEdit3)(const char*, float*, int); void (*igText)(const char*, const char*); BOOLEAN (*igButton)(const char*, Vec2);
    void (*igSameLine)(float,float); void (*igSeparator)(void); void (*igPushColor)(int, Vec4); void (*igPopColor)(int);
} ui;
static int check(const char *label, int *v){ u8 b=*v!=0; if(!ui.igCheckbox(label,&b)) return 0; *v=b; return 1; }
static void colored(const float *c, const char *t){ ui.igPushColor(0,(Vec4){c[0],c[1],c[2],1.0f}); ui.igText(t,0); ui.igPopColor(1); }
static void preview(const Settings *s, int bottom, int lang){
    static const float normal[3]={0.827f,0.827f,0.827f}; char b[64];
    if(s->labels){ wsprintfA(b,"[%s]",LANG_TAG[lang]); colored(s->col[bottom?BOT_NAME:TOP_NAME],b); ui.igSameLine(0,-1); }
    wsprintfA(b,"This line is %s.",LANG_NAME[lang]); colored(bottom?s->col[BOT_TEXT]:s->ownTop?s->col[TOP_TEXT]:normal,b);
}
// The language of each line. Picking the language of the other line swaps the two.
static int languages(Settings *s){
    static int same; const char *it[NLANG+1]; int now[2], ch=0, t=textLang(); pickLines(s,&now[0],&now[1]);
    for(int i=0;i<2;i++){
        int none=now[i]<0, c=none?0:now[i]; if(none) it[0]="Choose a language"; for(int j=0;j<NLANG;j++) it[j+none]=LANG_NAME[j];
        if(!ui.igCombo(i?"Second subtitle":"First subtitle",&c,it,NLANG+none,-1)||(c-=none)<0||c>=NLANG) continue;
        same = i&&none&&c==now[0]; if(same) continue;
        if(c==now[!i]){ *(i?&s->top:&s->bottom)=now[i]; now[!i]=now[i]; }
        else if(i) s->enabled=1;                                     // a new second language is meant to be seen
        *(i?&s->bottom:&s->top)=now[i]=c; ch=1;
    }
    if(same) ui.igText("This is already the language of the first subtitle. Choose another one.",0);
    if(now[1]>=0&&ui.igButton("Swap first and second",(Vec2){0,0})){ s->top=now[1]; s->bottom=now[0]; ch=1; }
    if((now[0]>=7&&now[0]!=t)||(now[1]>=7&&now[1]!=t)) ui.igText("Japanese and Chinese need the game itself in that language: its normal font has no such characters.",0);
    return ch;
}
static int keyButton(int which, int *key, const char *what){ // which: 1 = bottom line, 2 = freeze
    char b[96],k[8]; int ch=0; keyText(k,*key); wsprintfA(b,"%s###key%d", g_capture==which?"Press a key: A-Z, 0-9, F1-F24 (Esc cancels)":k, which);
    if(ui.igButton(b,(Vec2){0,0})) InterlockedExchange(&g_capture,which);
    ui.igSameLine(0,-1); ui.igText(what,0);
    if(*key){ ui.igSameLine(0,-1); wsprintfA(b,"Remove###clear%d",which); if(ui.igButton(b,(Vec2){0,0})){ *key=0; ch=1; } }
    return ch;
}
static void drawPage(void){
    AcquireSRWLockShared(&g_lock); Settings s=g_set; ReleaseSRWLockShared(&g_lock); int ch=0; char b[64];
    ch|=check("Show second subtitle",&s.enabled);
    ui.igSeparator(); ui.igText("LANGUAGES",0); ch|=languages(&s);
    ui.igSeparator(); ui.igText("KEYS (click a key to change it)",0);
    ch|=keyButton(1,&s.key,"Show / hide second subtitle");
    if(g_frz.addTask) ch|=keyButton(2,&s.freezeKey,"Freeze / continue the game (subtitles stay on screen)");
    else ui.igText("Freezing the game is not available with this game version.",0);
    ui.igSeparator(); ui.igText("COLOURS",0);
    ch|=check("Show language tags, such as [EN] and [DE]",&s.labels);
    if(s.labels) ch|=ui.igColorEdit3("First subtitle: language tag###tn",s.col[TOP_NAME],0)!=0;
    ch|=check("Change the text colour of the first subtitle",&s.ownTop);
    if(s.ownTop) ch|=ui.igColorEdit3("First subtitle: text###tt",s.col[TOP_TEXT],0)!=0;
    if(s.labels) ch|=ui.igColorEdit3("Second subtitle: language tag###bn",s.col[BOT_NAME],0)!=0;
    ch|=ui.igColorEdit3("Second subtitle: text###bt",s.col[BOT_TEXT],0)!=0;
    ui.igSeparator(); ui.igText("PREVIEW",0);
    int t,o; pickLines(&s,&t,&o);
    if(s.enabled&&o>=0){ preview(&s,0,t); preview(&s,1,o); }
    else { wsprintfA(b,"This line is %s.",LANG_NAME[t]); ui.igText(b,0); if(s.enabled) colored(s.col[BOT_TEXT],hint()); else ui.igText("(The second subtitle is off.)",0); }  // the game's own look
    ui.igSeparator(); ui.igText("Changes are saved automatically and show from the next subtitle on.",0);
    if(ui.igButton("Reset to defaults",(Vec2){0,0})){ s=DEFAULTS; ch=1; }
    if(ch){ AcquireSRWLockExclusive(&g_lock); g_set=s; ReleaseSRWLockExclusive(&g_lock); InterlockedExchange(&g_dirty,1); }
}
static void addMenu(void){
    HMODULE m=GetModuleHandleW(L"SFSEMenuFramework.dll");
    if(!m){ logf_("SFSE Menu Framework is not installed: no in-game settings page"); return; }
    const char *n[]={"AddSectionItem","igCheckbox","igCombo_Str_arr","igColorEdit3","igTextUnformatted","igButton","igSameLine","igSeparator","igPushStyleColor_Vec4","igPopStyleColor"};
    for(int i=0;i<10;i++) if(!(((void**)&ui)[i]=(void*)GetProcAddress(m,n[i]))){ logf_("SFSE Menu Framework has no %s: no in-game settings page",n[i]); return; }
    ui.AddSectionItem("Dual Subtitles/Settings",drawPage); g_menu=1; logf_("Settings page added to SFSE Menu Framework");
}

// ---- background thread: toggle key, key binding, language changes, saving ----
static int isDown(int k){ return (GetAsyncKeyState(k)&0x8000)!=0; }
static int tapped(int k, int *was){ // the lowest bit also reports a tap that began and ended between two looks
    int v=k?GetAsyncKeyState(k):0, down=(v&0x8000)!=0, hit=(down||(v&1))&&!*was; *was=down; return hit;
}
static int inFront(void){ DWORD pid=0; GetWindowThreadProcessId(GetForegroundWindow(),&pid); return pid==GetCurrentProcessId(); }
static int pressedKey(void){
    for(int k='0';k<='Z';k++) if((k<='9'||k>='A')&&isDown(k)) return k;
    for(int k=VK_F1;k<VK_F1+24;k++) if(isDown(k)) return k;
    return 0;
}
static void setKey(int which, int k){ // one key cannot do both
    AcquireSRWLockExclusive(&g_lock); int *a=which==2?&g_set.freezeKey:&g_set.key, *b=which==2?&g_set.key:&g_set.freezeKey;
    *a=k; if(*b==k) *b=0; ReleaseSRWLockExclusive(&g_lock); InterlockedExchange(&g_dirty,1);
}
static DWORD WINAPI worker(void *u){
    (void)u; int was=1, wasFrz=1, tick=0;
    for(;;Sleep(20)){
        AcquireSRWLockShared(&g_lock); int key=g_set.key, frz=g_set.freezeKey; ReleaseSRWLockShared(&g_lock);
        watchFreeze();
        if(g_capture){
            int k=pressedKey();
            if(inFront()&&(k||isDown(VK_ESCAPE))){ if(k) setKey(g_capture,k); InterlockedExchange(&g_capture,0); was=wasFrz=1; }
        } else {
            int hit=tapped(key,&was), hitFrz=tapped(frz,&wasFrz); if((hit||hitFrz)&&!inFront()) hit=hitFrz=0;
            if(hit){
                AcquireSRWLockExclusive(&g_lock); g_set.enabled=!g_set.enabled; ReleaseSRWLockExclusive(&g_lock); InterlockedExchange(&g_dirty,1);
            }
            if(hitFrz) setFrozen(!g_wantFrozen);
        }
        if(++tick%30==0){ refreshLanguage(); if(InterlockedExchange(&g_dirty,0)) saveSettings(); }
    }
}

// ---- setup ----
typedef struct { const char *sender; u32 type, len; void *data; } Message;
typedef struct { u32 version; BOOLEAN (*RegisterListener)(u32, const char*, void (*)(Message*)); } Messaging;
typedef struct { u32 version; void (*AddTask)(void *); } Tasks;
typedef struct { u32 sfse, runtime, version; void *(*QueryInterface)(u32); u32 (*GetPluginHandle)(void); } SFSEInterface;
static void onMessage(Message *m){ if(m&&m->type==0) addMenu(); if(m&&m->type==6&&g_frozen) setFrozen(0); } // 0 = all plugins are loaded, 6 = a save is about to load

static void cutToDir(wchar_t *p){ int i=lstrlenW(p); while(i && p[i-1]!='\\' && p[i-1]!='/') i--; p[i]=0; }
__attribute__((noinline)) static void setup(void){
    wchar_t docs[MAX_PATH];
    GetModuleFileNameW(0,g_dataDir,MAX_PATH); cutToDir(g_dataDir); lstrcatW(g_dataDir,L"Data\\");
    if(SHGetFolderPathW(0,CSIDL_PERSONAL,0,0,docs)==S_OK){
        lstrcpyW(g_logPath,docs); const wchar_t *d[]={L"\\My Games",L"\\Starfield",L"\\SFSE",L"\\Logs"};
        for(int i=0;i<4;i++){
            if(i==3){ lstrcpyW(g_iniPath,g_logPath); lstrcatW(g_iniPath,L"\\DualSubtitles.ini"); }
            lstrcatW(g_logPath,d[i]); CreateDirectoryW(g_logPath,0);
        }
        lstrcatW(g_logPath,L"\\DualSubtitles.log"); DeleteFileW(g_logPath);
    }
    loadSettings();
    if(g_iniPath[0]&&GetFileAttributesW(g_iniPath)==INVALID_FILE_ATTRIBUTES) g_dirty=1;   // first start: write the file, so that it can be edited
}

__declspec(dllexport) BOOLEAN SFSEPlugin_Load(const SFSEInterface *sfse){
    setup();
    Places at;
    if(!locate((u8*)GetModuleHandleW(0),&at)){ logf_("This game version is not supported; subtitles are left unchanged"); return 0; }
    if(!install(&at)){ logf_("Could not install the hooks"); return 0; }
    Tasks *tasks=sfse->QueryInterface(4);
    if(tasks&&tasks->AddTask&&locateFreeze((u8*)GetModuleHandleW(0))&&hookFreeze()) g_frz.addTask=tasks->AddTask; else logf_("Freeze key: not available with this game version");
    HANDLE h=CreateThread(0,0,worker,0,0,0); if(h) CloseHandle(h);
    Messaging *m=sfse->QueryInterface(1);
    if(!m||!m->RegisterListener(sfse->GetPluginHandle(),"SFSE",onMessage)) logf_("No SFSE messages: no in-game settings page");
    logf_("Dual Subtitles 1.4.9 ready");
    return 1;
}
BOOL WINAPI DllMain(HINSTANCE h, DWORD why, void *r){ (void)r; if(why==DLL_PROCESS_ATTACH) DisableThreadLibraryCalls(h); return TRUE; }
