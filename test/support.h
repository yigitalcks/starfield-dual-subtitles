// What all test programs share: the mod's code, and stand-ins for the game that its hooks are tried on.
// The source files are included instead of linked, so that the tests can also reach what is static in them.
#pragma once
#include <stdarg.h>
#include "../src/common.c"
#include "../src/memory.c"
#include "../src/archive.c"
#include "../src/settings.c"
#include "../src/languages.c"
#include "../src/tables.c"
#include "../src/lines.c"
#include "../src/history.c"
#include "../src/hooks.c"
#include "../src/freeze.c"
#include "../src/keys.c"
#include "../src/menu.c"
#include "../src/main.c"

enum { EN, DE, FR, ES, IT, PL }; // positions in g_languages

// ---- results ----
static int g_failures;

static void say(const char *format, ...) {
    char text[1100];
    va_list args;
    va_start(args, format);
    int n = wvsprintfA(text, format, args);
    va_end(args);
    DWORD written;
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), text, n, &written, 0);
}

static void expect(int ok, const char *what) {
    say("%s  %s\n", ok ? "ok  " : "FAIL", what);
    g_failures += !ok;
}

static void expectText(const char *actual, const char *wanted, const char *what) {
    int ok = !lstrcmpA(actual, wanted);
    expect(ok, what);
    if (!ok)
        say("      wanted: %s\n      got:    %s\n", wanted, actual);
}

static int countOf(const char *text, const char *part) {
    int n = 0, length = lstrlenA(part);
    for (; *text; text++)
        n += !memcmp(text, part, length);
    return n;
}

static u32 heapBlocks(void) {
    PROCESS_HEAP_ENTRY entry;
    entry.lpData = 0;
    u32 n = 0;
    while (HeapWalk(GetProcessHeap(), &entry))
        n += (entry.wFlags & PROCESS_HEAP_ENTRY_BUSY) != 0;
    return n;
}

// ---- stand-ins for the game's functions ----
typedef struct {
    char text[4000];
} GameText;

static char *g_testLanguage = "en"; // the language the game is set to

static StringTable *gameLoadTable(StringTable *table, const char *plugin, const char *extension,
                                  u8 inMemory) {
    (void)extension;
    u32 size;
    AcquireSRWLockExclusive(&g_loadLock);
    u8 *file = loadTableFile(plugin, g_testLanguage, &size);
    ReleaseSRWLockExclusive(&g_loadLock);
    memset(table, 0, sizeof *table);
    if (!file || !inMemory)
        return table;
    table->count = *(u32 *)file;
    u32 entriesSize = table->count * sizeof(Entry), textsSize = size - FILE_HEADER - entriesSize;
    table->entries = memAlloc(entriesSize);
    table->texts = memAlloc(textsSize);
    memcpy(table->entries, file + FILE_HEADER, entriesSize);
    memcpy(table->texts, file + FILE_HEADER + entriesSize, textsSize);
    memFree(file);
    return table;
}

static void freeGameTable(StringTable *table) {
    memFree(table->entries);
    memFree(table->texts);
    memset(table, 0, sizeof *table);
}

static void *gameAssign(void *to, const char *text) {
    lstrcpynA(((GameText *)to)->text, text, sizeof(GameText));
    return to;
}

static void gameLookup(StringTable *table, u32 id, void *result) {
    const Entry *entry = findEntry(table->entries, table->count, id);
    gameAssign(result, entry ? (char *)table->texts + entry->offset + 4 : "");
}

static void gameSend(void *value, void *a, void *movie, u64 where) { // "movie" receives the text
    (void)a;
    (void)where;
    gameAssign(movie, textOfGameString(*(u8 **)((u8 *)value + 0x18)));
}

// ---- hooking the stand-ins ----
// A function that starts with the game's real first bytes, undoes what they did and jumps to our stand-in.
static void *standIn(const u16 *signature, u32 length, const u8 *undo, u32 undoLength, void *to) {
    u8 *code = VirtualAlloc(0, 128, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    for (u32 i = 0; i < length; i++)
        code[i] = (u8)signature[i];
    memcpy(code + length, undo, undoLength);
    writeJump(code + length + undoLength, to);
    return code;
}

static LoadTableFn g_loadTable; // the hooked functions, as the game calls them
static LookupFn g_lookup;
static SendTextFn g_sendByIndex, g_sendByName;

static int hookStandIns(SendTextFn send) {
    static const u8 UNDO_LOOKUP[] = {0x41, 0x5c, 0x5f, 0x5e, 0x5d}; // pop r12, rdi, rsi, rbp
    static const u8 UNDO_SEND[] = {0x48, 0x83, 0xc4, 0x20, 0x5f};   // add rsp, 20h; pop rdi
    g_assignString = gameAssign;
    g_gameLanguageCode = &g_testLanguage;
    g_searched = 1; // the language is not looked for in the test program itself
    g_loadTable = standIn(SIG_LOAD_TABLE, 15, 0, 0, gameLoadTable);
    g_lookup = standIn(SIG_LOOKUP, 14, UNDO_LOOKUP, sizeof UNDO_LOOKUP, gameLookup);
    g_sendByIndex = standIn(SIG_SEND_BY_INDEX, 14, UNDO_SEND, sizeof UNDO_SEND, send);
    g_sendByName = standIn(SIG_SEND_BY_NAME, 14, UNDO_SEND, sizeof UNDO_SEND, send);
    TextFunctions functions = {(u8 *)g_loadTable, (u8 *)g_lookup, (u8 *)g_sendByIndex, (u8 *)g_sendByName};
    return installTextHooks(&functions);
}

// Sends a stored line to the screen like the game does. field = 0: the text field is given by its index.
// linked: the text is reached through a second string, as with every string the game has copied.
static void sendToScreen(const char *stored, const char *field, int linked, GameText *screen) {
    u32 length = lstrlenA(stored) + 1;
    u8 *string = memAlloc(STRING_HEADER + length), link[STRING_HEADER];
    memset(string, 0, STRING_HEADER);
    memcpy(string + STRING_HEADER, stored, length);
    memset(link, 0, sizeof link);
    *(u8 **)(link + 8) = string;
    *(u32 *)(link + 0x14) = 2;
    u64 value[4] = {0, 0, 0, (u64)(linked ? link : string)};
    if (field)
        g_sendByName(value, 0, screen, (u64)field);
    else
        g_sendByIndex(value, 0, screen, 0);
    memFree(string);
}

// ---- settings ----
static Settings dualSettings(int first, int second) {
    Settings s = DEFAULT_SETTINGS;
    s.enabled = 1;
    s.first = first;
    s.second = second;
    return s;
}

static void useSettings(Settings s) { // like the settings page and then the background thread
    AcquireSRWLockExclusive(&g_lock);
    g_settings = s;
    ReleaseSRWLockExclusive(&g_lock);
    loadChosenLanguages();
}

static void forgetTables(void) { // as after a new start of the game
    AcquireSRWLockExclusive(&g_loadLock);
    AcquireSRWLockExclusive(&g_lock);
    for (u32 i = 0; i < g_tableCount; i++)
        for (int k = 0; k < 2; k++)
            freeTranslation(&g_tables[i].translations[k]);
    g_tableCount = 0;
    g_loadedLanguages[0] = g_loadedLanguages[1] = NOTHING_LOADED_YET;
    ReleaseSRWLockExclusive(&g_lock);
    ReleaseSRWLockExclusive(&g_loadLock);
}

// ---- several threads at once ----
static StringTable *g_stressTable;
static volatile LONG g_stopReaders, g_linesRead, g_malformed;

static DWORD WINAPI readLines(void *seed) {
    GameText *stored = memAlloc(sizeof *stored), *screen = memAlloc(sizeof *screen);
    for (u32 i = (u32)(size_t)seed * 7919; !g_stopReaders; i += 31) {
        g_lookup(g_stressTable, g_stressTable->entries[i % g_stressTable->count].id, stored);
        sendToScreen(stored->text, 0, i & 1, screen);
        const char *text = screen->text;
        int breaks = countOf(text, "<br>"), opened = countOf(text, "<font ");
        if (countOf(text, " ds=") || breaks > 1 || opened != countOf(text, "</font>") || (breaks && !opened))
            InterlockedIncrement(&g_malformed);
        InterlockedIncrement(&g_linesRead);
    }
    memFree(stored);
    memFree(screen);
    return 0;
}

// Reads lines in three threads while languages and settings change. Every text must stay well formed.
static void testManyThreads(StringTable *table) {
    HANDLE threads[3];
    g_stressTable = table;
    g_stopReaders = 0;
    for (size_t i = 0; i < COUNT(threads); i++)
        threads[i] = CreateThread(0, 0, readLines, (void *)(i + 1), 0, 0);
    for (int i = 0; i < 24; i++) {
        Settings s = dualSettings(i % 10 - 1, i * 7 % 10 - 1);
        s.enabled = i % 5 != 0;
        s.showTags = i & 1;
        useSettings(s);
        Sleep(20);
    }
    g_stopReaders = 1;
    WaitForMultipleObjects(COUNT(threads), threads, TRUE, INFINITE);
    for (size_t i = 0; i < COUNT(threads); i++)
        CloseHandle(threads[i]);
    say("      %d lines read, %d malformed\n", (int)g_linesRead, (int)g_malformed);
    expect(g_linesRead > 0 && !g_malformed, "threads: lines stay well formed while everything changes");
}

static void testLeaks(StringTable *table) {
    u32 before = 0;
    for (int round = 0; round < 2; round++) { // the first round only fills what is kept for good
        for (int i = 0; i < 12; i++) {
            GameText stored, screen;
            useSettings(dualSettings(i % 3 ? FR + i % 2 : NO_LANGUAGE, i % 4 ? ES + i % 3 : NO_LANGUAGE));
            for (u32 k = 0; k < 1000; k++) {
                g_lookup(table, table->entries[k % table->count].id, &stored);
                sendToScreen(stored.text, 0, k & 1, &screen);
            }
        }
        useSettings(DEFAULT_SETTINGS);
        if (!round)
            before = heapBlocks();
    }
    u32 after = heapBlocks();
    say("      %u memory blocks before, %u after\n", before, after);
    expect(after <= before + 4, "memory: nothing is left behind"); // a few belong to Windows
}
