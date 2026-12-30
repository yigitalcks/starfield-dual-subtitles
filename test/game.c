// Tries the mod on the files of the installed game. Usage: game.exe <Starfield folder\> <output file>
// verify.py then checks every line of the output with a separate implementation.
#include "support.h"

// ---- finding functions in the real exe ----
// Where the signatures lead in game versions that were checked by hand. After a game update the addresses are
// only printed: when the mod works in the game, add a row below.
typedef struct {
    u32 loadTable, lookup, sendByIndex, sendByName, assignString, language;
    u32 game, ui, pause, isMenuOpen, subtitleUpdate, pauseCounter, readAnswer;
} Addresses;

static const struct {
    const char *version;
    u32 stamp; // TimeDateStamp in the header of the exe
    Addresses at;
} KNOWN_VERSIONS[] = {
    {"1.16.244",
     0x6a1e0c18,
     {.loadTable = 0x647820,
      .lookup = 0x6491d0,
      .sendByIndex = 0x38c130,
      .sendByName = 0x38c180,
      .assignString = 0x28cb9c0,
      .language = 0x5903c88,
      .game = 0x5e71710,
      .ui = 0x5fd9b80,
      .pause = 0x2544a40,
      .isMenuOpen = 0x2544ec0,
      .subtitleUpdate = 0x1ee03e0,
      .pauseCounter = 0x4b4,
      .readAnswer = 0x1eb9af0}},
};

static void testLanguageSetting(u8 *exe, u32 address) {
    // After it has read sLanguage=de, the game leaves the setting with a new value and a new name.
    u8 **setting = (u8 **)(exe + address - 8); // {vtable, value, default value, name}
    u8 *oldValue = setting[1], *oldName = setting[3];
    char *name = memAlloc(32), *value = memAlloc(8);
    lstrcpyA(name, "SLanguage:General");
    lstrcpyA(value, "de");
    setting[1] = (u8 *)value;
    setting[3] = (u8 *)name;
    g_gameLanguageCode = findGameSetting(exe, "sLanguage:General");
    expect((u8 *)g_gameLanguageCode == (u8 *)(setting + 1) && gameLanguage() == DE,
           "exe: language setting found after an ini file changed it");
    setting[1] = oldValue;
    setting[3] = oldName;
    memFree(name);
    memFree(value);
}

static void testExe(const wchar_t *folder) {
    wchar_t path[MAX_PATH * 2];
    lstrcpyW(path, folder);
    lstrcatW(path, L"Starfield.exe");
    u8 *exe = (u8 *)LoadLibraryExW(path, 0, DONT_RESOLVE_DLL_REFERENCES);
    TextFunctions text;
    int textFound = exe && findTextFunctions(exe, &text);
    int freezeFound = exe && findFreezeFunctions(exe);
    u8 *language = exe ? findGameSetting(exe, "sLanguage:General") : 0;
    expect(textFound, "exe: text functions found");
    expect(freezeFound, "exe: functions for the freeze key found");
    expect(language != 0, "exe: language setting found");
    u8 *readAnswer = exe ? findReadAnswer(exe) : 0;
    expect(readAnswer != 0, "exe: function for the player's answers found");
    if (!textFound || !freezeFound || !language || !readAnswer)
        return;

#define OFFSET(p) ((u32)((u8 *)(p) - exe))
    Addresses found = {.loadTable = OFFSET(text.loadTable),
                       .lookup = OFFSET(text.lookup),
                       .sendByIndex = OFFSET(text.sendByIndex),
                       .sendByName = OFFSET(text.sendByName),
                       .assignString = OFFSET(g_assignString),
                       .language = OFFSET(language),
                       .game = OFFSET(g_freeze.game),
                       .ui = OFFSET(g_freeze.ui),
                       .pause = OFFSET(g_freeze.pause),
                       .isMenuOpen = OFFSET(g_freeze.isMenuOpen),
                       .subtitleUpdate = OFFSET(g_freeze.subtitleUpdate),
                       .pauseCounter = g_freeze.pauseCounter,
                       .readAnswer = OFFSET(readAnswer)};
    static const char *const NAMES[] = {
        "loadTable", "lookup", "sendByIndex", "sendByName",     "assignString", "language",  "game",
        "ui",        "pause",  "isMenuOpen",  "subtitleUpdate", "pauseCounter", "readAnswer"};
    u32 stamp = ((IMAGE_NT_HEADERS64 *)(exe + ((IMAGE_DOS_HEADER *)exe)->e_lfanew))->FileHeader.TimeDateStamp;
    const Addresses *known = 0;
    for (int i = 0; i < (int)COUNT(KNOWN_VERSIONS); i++)
        if (KNOWN_VERSIONS[i].stamp == stamp) {
            known = &KNOWN_VERSIONS[i].at;
            say("      game version %s\n", KNOWN_VERSIONS[i].version);
        }
    if (known)
        expect(!memcmp(known, &found, sizeof found), "exe: the addresses are the known ones");
    else
        say("      NEW GAME VERSION, stamp 0x%x. Found:\n", stamp);
    for (int i = 0; i < (int)COUNT(NAMES); i++)
        if (!known || ((u32 *)known)[i] != ((u32 *)&found)[i])
            say("      .%s = 0x%x\n", NAMES[i], ((u32 *)&found)[i]);
    testLanguageSetting(exe, found.language);
}

// ---- the game's tables ----
#define MAX_PLUGINS 64
static char g_plugins[MAX_PLUGINS][100]; // every plugin with English dialogue: the game, its DLCs, Creations
static int g_pluginCount;
static StringTable g_gameTables[MAX_PLUGINS];

static void findPlugins(void) {
    static const char START[] = "strings/", END[] = "_en.ilstrings";
    u32 startLength = sizeof START - 1, endLength = sizeof END - 1;
    buildIndex();
    g_indexBuilt = 1;
    for (u32 i = 0; i < g_fileCount; i++) {
        const char *name = g_files[i].name;
        u32 length = lstrlenA(name);
        if (length <= startLength + endLength || !sameName(name, startLength, START) ||
            !sameName(name + length - endLength, endLength, END))
            continue;
        char plugin[100];
        lstrcpynA(plugin, name + startLength, min(sizeof plugin, length - startLength - endLength + 1));
        int known = 0;
        for (int k = 0; k < g_pluginCount; k++)
            known |= !lstrcmpiA(plugin, g_plugins[k]);
        if (!known && g_pluginCount < MAX_PLUGINS)
            lstrcpyA(g_plugins[g_pluginCount++], plugin);
    }
    expect(g_pluginCount > 0, "archives: dialogue tables found");
}

static void loadGameTables(void) {
    for (int i = 0; i < g_pluginCount; i++) {
        freeGameTable(&g_gameTables[i]);
        g_loadTable(&g_gameTables[i], g_plugins[i], ".ILSTRINGS", 0);
    }
}

static StringTable *largestTable(void) {
    StringTable *largest = &g_gameTables[0];
    for (int i = 0; i < g_pluginCount; i++) {
        say("      %s: %u lines\n", g_plugins[i], g_gameTables[i].count);
        if (g_gameTables[i].count > largest->count)
            largest = &g_gameTables[i];
    }
    return largest;
}

// The game fetches every line once and keeps it. All later changes must work on these texts.
static char **g_storedLines[MAX_PLUGINS];

static void storeAllLines(void) {
    static GameText stored;
    for (int i = 0; i < g_pluginCount; i++) {
        u32 count = g_gameTables[i].count;
        if (!g_storedLines[i]) {
            g_storedLines[i] = memAlloc((count + 1) * sizeof(char *));
            memset(g_storedLines[i], 0, (count + 1) * sizeof(char *));
        }
        for (u32 k = 0; k < count; k++) {
            memFree(g_storedLines[i][k]);
            g_lookup(&g_gameTables[i], g_gameTables[i].entries[k].id, &stored);
            g_storedLines[i][k] = memAlloc(lstrlenA(stored.text) + 1);
            lstrcpyA(g_storedLines[i][k], stored.text);
        }
    }
}

// ---- scenarios ----
// Lines are stored with one choice of languages and shown with another. NO_LANGUAGE as the first subtitle
// means that it follows the game.
typedef struct {
    const char *look; // a name that verify.py knows
    char *game;       // language of the game
    int storedFirst, storedSecond, first, second;
} Scenario;

static const Scenario SCENARIOS[] = {
    {"dual", "en", NO_LANGUAGE, DE, NO_LANGUAGE, DE},
    {"off", "en", NO_LANGUAGE, DE, NO_LANGUAGE, DE},
    {"dual", "en", NO_LANGUAGE, DE, DE, EN}, // swapped
    {"plain", "en", NO_LANGUAGE, DE, NO_LANGUAGE, FR},
    {"dual", "en", NO_LANGUAGE, DE, FR, IT},
    {"dual", "en", FR, IT, FR, IT}, // neither is the game's
    {"off", "en", FR, IT, FR, IT},
    {"dual", "en", FR, IT, IT, EN},
    {"dual", "de", EN, DE, EN, DE}, // a German game
    {"off", "de", EN, DE, EN, DE},
    {"dual", "de", EN, DE, NO_LANGUAGE, EN},
    {"dual", "de", EN, DE, EN, FR},
    {"off", "de", NO_LANGUAGE, NO_LANGUAGE, NO_LANGUAGE, NO_LANGUAGE}, // as after the installation
    {"hint", "de", NO_LANGUAGE, NO_LANGUAGE, NO_LANGUAGE, NO_LANGUAGE},
    {"dual", "de", NO_LANGUAGE, NO_LANGUAGE, NO_LANGUAGE, FR},
};

static HANDLE g_output;
static u8 g_buffer[1 << 20];
static u32 g_buffered;

static void flushOutput(void) {
    DWORD written;
    WriteFile(g_output, g_buffer, g_buffered, &written, 0);
    g_buffered = 0;
}

// Record: table (4 bytes), id of the line (4), length (4), text. Table 0xffffffff starts a scenario.
#define SCENARIO_RECORD 0xffffffff
static void writeRecord(u32 table, u32 id, const char *text) {
    u32 header[3] = {table, id, lstrlenA(text)};
    if (g_buffered + sizeof header + header[2] > sizeof g_buffer)
        flushOutput();
    memcpy(g_buffer + g_buffered, header, sizeof header);
    memcpy(g_buffer + g_buffered + sizeof header, text, header[2]);
    g_buffered += sizeof header + header[2];
}

static void codesOf(const Settings *s, char *text) { // "en,fr": what is shown first and second, "-" = nothing
    int first, second;
    chooseLanguages(s, &first, &second);
    wsprintfA(text, "%s,%s", g_languages[first].code, second < 0 ? "-" : g_languages[second].code);
}

static void runScenario(const Scenario *s) {
    static int storedFirst = -2, storedSecond;
    static const char *storedGame;
    if (storedFirst != s->storedFirst || storedSecond != s->storedSecond || lstrcmpA(storedGame, s->game)) {
        g_testLanguage = s->game;
        forgetTables();
        g_settings = dualSettings(s->storedFirst, s->storedSecond);
        loadGameTables();
        storeAllLines();
        storedFirst = s->storedFirst;
        storedSecond = s->storedSecond;
        storedGame = s->game;
    }
    Settings stored = dualSettings(s->storedFirst, s->storedSecond),
             shown = dualSettings(s->first, s->second);
    if (!lstrcmpA(s->look, "off"))
        shown.enabled = 0;
    if (!lstrcmpA(s->look, "plain")) {
        shown.showTags = 0;
        shown.useFirstColor = 1;
        colorFromText("#112233", shown.colors[FIRST_TEXT]);
    }
    useSettings(shown);

    char storedCodes[24], shownCodes[24], title[100];
    codesOf(&stored, storedCodes);
    codesOf(&shown, shownCodes);
    wsprintfA(title, "%s %s %s %s", s->look, s->game, storedCodes, shownCodes);
    writeRecord(SCENARIO_RECORD, 0, title);
    static GameText screen;
    for (int i = 0; i < g_pluginCount; i++)
        for (u32 k = 0; k < g_gameTables[i].count; k++) {
            sendToScreen(g_storedLines[i][k], k % 3 ? "sSubtitleText" : 0, k & 1, &screen);
            writeRecord(i, g_gameTables[i].entries[k].id, screen.text);
        }
}

static void writeScenarios(const wchar_t *path) {
    g_output = CreateFileW(path, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
    if (g_output == INVALID_HANDLE_VALUE) {
        expect(0, "output file");
        return;
    }
    static char names[MAX_PLUGINS * 101]; // the first record: names of the tables
    for (int i = 0; i < g_pluginCount; i++) {
        lstrcatA(names, i ? " " : "");
        lstrcatA(names, g_plugins[i]);
    }
    writeRecord(SCENARIO_RECORD, 1, names);
    g_menuAvailable = 1; // the hint names the settings page
    for (int i = 0; i < (int)COUNT(SCENARIOS); i++)
        runScenario(&SCENARIOS[i]);
    flushOutput();
    CloseHandle(g_output);
}

void start(void) {
    int count;
    wchar_t **arguments = CommandLineToArgvW(GetCommandLineW(), &count);
    if (count != 3) {
        say("Usage: game.exe <Starfield folder\\> <output file>\n");
        ExitProcess(2);
    }
    lstrcpyW(g_dataDir, arguments[1]);
    lstrcatW(g_dataDir, L"Data\\");
    g_settings = dualSettings(NO_LANGUAGE, DE);
    testExe(arguments[1]);
    expect(hookStandIns(gameSend), "hooks installed");
    findPlugins();
    loadGameTables();
    StringTable *largest = largestTable();
    expect(largest->count > 0, "archives: dialogue loaded");
    if (largest->count) {
        testManyThreads(largest);
        testLeaks(largest);
    }
    writeScenarios(arguments[2]);
    say("%d failed\n", g_failures);
    ExitProcess(g_failures != 0);
}
