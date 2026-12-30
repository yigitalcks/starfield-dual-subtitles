// Measures what the mod costs. Usage: bench.exe <Starfield folder\>
#include "support.h"

#define FULL_LINE 0x1478 // "We got boarders, Captain!" in Starfield.esm; any line with a translation will do

static u64 g_ticksPerSecond;

static u64 now(void) {
    LARGE_INTEGER ticks;
    QueryPerformanceCounter(&ticks);
    return ticks.QuadPart;
}

static u32 msSince(u64 start) {
    return (u32)((now() - start) * 1000 / g_ticksPerSecond);
}

static u32 heapKB(void) {
    PROCESS_HEAP_ENTRY entry;
    entry.lpData = 0;
    u64 bytes = 0;
    while (HeapWalk(GetProcessHeap(), &entry))
        if (entry.wFlags & PROCESS_HEAP_ENTRY_BUSY)
            bytes += entry.cbData + entry.cbOverhead;
    return (u32)(bytes >> 10);
}

static void sendNothing(void *value, void *a, void *movie, u64 where) {
    (void)value;
    (void)a;
    (void)movie;
    (void)where;
}

// Runs the code "times" times, five times over, and prints the best average.
#define MEASURE(what, times, code)                                                                           \
    do {                                                                                                     \
        u64 best = ~0ull;                                                                                    \
        for (int round = 0; round < 5; round++) {                                                            \
            u64 start = now();                                                                               \
            for (int i = 0; i < (times); i++)                                                                \
                code;                                                                                        \
            best = min(best, (now() - start) * 1000000000 / g_ticksPerSecond / (times));                     \
        }                                                                                                    \
        say("%6u ns  %s\n", (u32)best, what);                                                                \
    } while (0)

void start(void) {
    int count;
    wchar_t **arguments = CommandLineToArgvW(GetCommandLineW(), &count);
    if (count != 2) {
        say("Usage: bench.exe <Starfield folder\\>\n");
        ExitProcess(2);
    }
    LARGE_INTEGER frequency;
    QueryPerformanceFrequency(&frequency);
    g_ticksPerSecond = frequency.QuadPart;
    lstrcpyW(g_dataDir, arguments[1]);
    lstrcatW(g_dataDir, L"Data\\");
    g_settings = dualSettings(NO_LANGUAGE, DE);
    hookStandIns(sendNothing);

    StringTable table;
    gameLoadTable(&table, "Starfield.esm", ".ILSTRINGS", 1); // so that the files are in the cache
    freeGameTable(&table);
    u32 before = heapKB();
    u64 started = now();
    gameLoadTable(&table, "Starfield.esm", ".ILSTRINGS", 1);
    u32 gameMs = msSince(started), gameKB = heapKB() - before;
    started = now();
    addTable(&table, "Starfield.esm");
    say("second language: %u ms and %u KB more (the game's own table: %u ms, %u KB)\n", msSince(started),
        heapKB() - before - gameKB, gameMs, gameKB);

    started = now();
    for (u32 i = 0; i < table.count; i++)
        memFree(storeLine(&table, table.entries[i].id));
    say("packing all %u lines: %u ms\n", table.count, msSince(started));

    static GameText stored;
    static u8 string[STRING_HEADER + sizeof(GameText)];
    char *text = (char *)string + STRING_HEADER;
    u64 value[4] = {0, 0, 0, (u64)string};
    lstrcpyA(text, "An ordinary interface text");
    MEASURE("ordinary text, without the mod", 1000000, g_origSendByIndex(value, 0, 0, 0));
    MEASURE("ordinary text", 1000000, g_sendByIndex(value, 0, 0, 0));
    MEASURE("ordinary text, sent by name", 1000000, g_sendByName(value, 0, 0, (u64) "sSpeakerName"));
    g_lookup(&table, FULL_LINE, &stored);
    lstrcpyA(text, stored.text);
    if (!findMark(text))
        say("The line has no translation: choose another FULL_LINE\n");
    MEASURE("dual subtitle", 100000, g_sendByIndex(value, 0, 0, 0));
    MEASURE("background thread: following the settings", 20000, loadChosenLanguages());
    int wasDown = 0;
    MEASURE("background thread: looking at a key", 20000, wasTapped('J', &wasDown));
    ExitProcess(0);
}
