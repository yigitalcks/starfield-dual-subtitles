// Tests that need no game: they write small tables of their own into the folder given as the only argument.
// Usage: unit.exe <empty folder\>
#include "support.h"

// ---- the test's own dialogue ----
#define BOARDERS 0x10
#define WELCOME 0x20 // contains a tag that the game replaces while it loads the line
#define VASCO 0x30   // the same in every language
#define ENGLISH_ONLY 0x40
#define EMPTY 0x50
#define UNKNOWN 0x60

#define BOARDERS_EN "We got boarders, Captain!"
#define BOARDERS_DE "Captain, wir werden geentert!"
#define BOARDERS_FR "On nous aborde, capitaine\xc2\xa0!"
#define BOARDERS_IT "Ci abbordano, capitano!"
#define BOARDERS_TR "Gemimize \xc3\xa7\xc4\xb1kt\xc4\xb1lar, Kaptan\xc4\xb1m!"

typedef struct {
    u32 id;
    const char *text;
} Line;

static const Line ENGLISH[] = {{BOARDERS, BOARDERS_EN},
                               {WELCOME, "Welcome, <Alias=Player>."},
                               {VASCO, "Vasco"},
                               {ENGLISH_ONLY, "Only in English"},
                               {EMPTY, ""}};
static const Line GERMAN[] = {
    {BOARDERS, BOARDERS_DE}, {WELCOME, "Willkommen, <Alias=Player>."}, {VASCO, "Vasco"}, {EMPTY, ""}};
static const Line FRENCH[] = {
    {BOARDERS, BOARDERS_FR}, {WELCOME, "Bienvenue, <Alias=Player>."}, {VASCO, "Vasco"}, {EMPTY, ""}};
static const Line ITALIAN[] = {{BOARDERS, BOARDERS_IT}, {VASCO, "Vasco"}};
static const Line TURKISH[] = {{VASCO, "Vasco"}, {BOARDERS, BOARDERS_TR}}; // not sorted by id

static wchar_t g_folder[MAX_PATH]; // the argument

static void writeFile(const wchar_t *name, const void *bytes, u32 size) { // in <folder>\strings or <folder>
    wchar_t path[MAX_PATH * 3];
    DWORD written = 0;
    dataPath(path, name);
    HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
    if (file != INVALID_HANDLE_VALUE) {
        WriteFile(file, bytes, size, &written, 0);
        CloseHandle(file);
    }
    if (written != size)
        expect(0, "test file written");
}

static u32 buildTable(u8 *to, const Line *lines, u32 count) { // returns the size
    Entry *entries = (Entry *)(to + FILE_HEADER);
    u8 *texts = (u8 *)(entries + count);
    u32 size = 0;
    for (u32 i = 0; i < count; i++) {
        u32 length = lstrlenA(lines[i].text) + 1;
        entries[i] = (Entry){lines[i].id, size};
        *(u32 *)(texts + size) = length;
        memcpy(texts + size + 4, lines[i].text, length);
        size += 4 + length;
    }
    *(u32 *)to = count;
    *(u32 *)(to + 4) = size;
    return (u32)(texts + size - to);
}

static void writeTable(const wchar_t *name, const Line *lines, u32 count) {
    u8 file[2000];
    writeFile(name, file, buildTable(file, lines, count));
}
#define WRITE_TABLE(name, lines) writeTable(L"strings\\" name, lines, COUNT(lines))

// An archive with one table. packedSize 0 = not compressed.
static u32 buildArchive(u8 *to, u32 version, const char *name, u32 packedSize) {
    u32 header = version == 2 ? 32 : version == 3 ? 36 : 24;
    u8 *record = to + header, *contents = record + BA2_RECORD_SIZE;
    memset(to, 0, header + BA2_RECORD_SIZE);
    u32 size = buildTable(contents, GERMAN, COUNT(GERMAN));
    memcpy(to, "BTDX", 4);
    memcpy(to + 8, "GNRL", 4);
    *(u32 *)(to + 4) = version;
    *(u32 *)(to + 12) = 1;
    *(u64 *)(to + 16) = contents + size - to;
    *(u64 *)(record + 16) = contents - to;
    *(u32 *)(record + 24) = packedSize;
    *(u32 *)(record + 28) = size;
    u8 *names = contents + size;
    *(u16 *)names = (u16)lstrlenA(name);
    memcpy(names + 2, name, lstrlenA(name));
    return (u32)(names + 2 + lstrlenA(name) - to);
}

static void writeTestFiles(void) {
    wchar_t strings[MAX_PATH * 3];
    dataPath(strings, L"strings");
    CreateDirectoryW(strings, 0);
    WRITE_TABLE(L"starfield_en.ilstrings", ENGLISH);
    WRITE_TABLE(L"starfield_de.ilstrings", GERMAN);
    WRITE_TABLE(L"starfield_fr.ilstrings", FRENCH);
    WRITE_TABLE(L"starfield_it.ilstrings", ITALIAN);
    WRITE_TABLE(L"starfield_tr.ilstrings", TURKISH);
    WRITE_TABLE(L"Starfield_UK.ILSTRINGS", TURKISH);
    WRITE_TABLE(L"starfield_t-r.ilstrings", TURKISH); // these four are no translations of the game
    WRITE_TABLE(L"starfield_.ilstrings", TURKISH);
    WRITE_TABLE(L"starfield_toolongcode.ilstrings", TURKISH);
    WRITE_TABLE(L"othermod_ru.ilstrings", TURKISH);
    static const u32 DAMAGED[] = {0x7fffffff, 8, BOARDERS, 0}; // says that it has two billion lines
    writeFile(L"strings\\damaged_de.ilstrings", DAMAGED, sizeof DAMAGED);

    u8 archive[2000];
    writeFile(L"v1.ba2", archive, buildArchive(archive, 1, "strings/version1_de.ilstrings", 0));
    writeFile(L"v2.ba2", archive, buildArchive(archive, 2, "Strings\\Version2_de.ILSTRINGS", 0));
    writeFile(L"v3.ba2", archive, buildArchive(archive, 3, "strings/version3_de.ilstrings", 0));
    writeFile(L"packed.ba2", archive, buildArchive(archive, 2, "strings/packed_de.ilstrings", 50));
    u32 size = buildArchive(archive, 2, "strings/cut_de.ilstrings", 0);
    writeFile(L"cut.ba2", archive, size - 10);
    writeFile(L"short.ba2", archive, 10);
    *(u32 *)(archive + 12) = 0xffffffff;
    writeFile(L"count.ba2", archive, size);
}

// ---- helpers ----
static StringTable g_game; // Starfield.esm as the game has loaded it

static void startGame(char *language, Settings settings) {
    forgetTables();
    g_testLanguage = language;
    g_settings = settings;
    freeGameTable(&g_game);
    g_loadTable(&g_game, "Starfield.esm", ".ILSTRINGS", 0);
}

static const char *store(u32 id) {
    static GameText stored;
    g_lookup(&g_game, id, &stored);
    return stored.text;
}

static const char *showIn(const char *stored, const char *field) {
    static GameText screen;
    static int linked;
    sendToScreen(stored, field, linked = !linked, &screen);
    return screen.text;
}

static const char *show(const char *stored) {
    return showIn(stored, "sSubtitleText");
}

#define TAG_1(tag) "<font color='#E0A040'>[" tag "]</font> "
#define TAG_2(tag) "<font color='#5AA9FF'>[" tag "]</font> "
#define TEXT_2(text) "<font color='#5AA9FF'>" text "</font>"
#define DUAL(tag1, text1, tag2, text2) TAG_1(tag1) text1 "<br>" TAG_2(tag2) TEXT_2(text2)

// ---- memory.c ----
static void testSignatures(void) {
    static u8 code[] = {1, 2, 3, 4, 1, 2, 9, 4, 7, 8};
    static const u16 ONCE[] = {2, 3}, WITH_ANY[] = {7, ANY}, TWICE[] = {1, 2, ANY, 4}, NEVER[] = {8, 9};
    expect(FIND(code, sizeof code, ONCE) == code + 1 && FIND(code, sizeof code, WITH_ANY) == code + 8,
           "signature: found, at the very end too");
    expect(!FIND(code, sizeof code, TWICE) && !FIND(code, sizeof code, NEVER),
           "signature: refused when it is missing or not unique");
}

// ---- archive.c ----
static int canLoad(const char *plugin) {
    u32 size;
    u8 *file = loadTableFile(plugin, "de", &size);
    int ok = file && *(u32 *)file == COUNT(GERMAN);
    memFree(file);
    return ok;
}

static void testArchives(void) {
    expect(canLoad("Starfield.esm"), "archives: loose file");
    expect(canLoad("Version1.esm") && canLoad("Version2.esm") && canLoad("Version3"),
           "archives: .ba2 versions 1, 2 and 3");
    expect(!canLoad("Packed.esm") && !canLoad("Cut.esm") && !canLoad("Missing.esm"),
           "archives: compressed, damaged and missing tables are skipped");
}

// ---- tables.c and lines.c ----
static void testLines(void) {
    startGame("en", dualSettings(NO_LANGUAGE, DE));
    const char *line = store(BOARDERS);
    expectText(show(line), DUAL("EN", BOARDERS_EN, "DE", BOARDERS_DE), "lines: two languages");
    expectText(showIn(line, 0), DUAL("EN", BOARDERS_EN, "DE", BOARDERS_DE),
               "lines: text field given by index");
    expectText(showIn(line, "sResponseText"), BOARDERS_EN, "lines: Precognition preview has no colours");
    expectText(show("Any <b>other</b><br>text"), "Any <b>other</b><br>text", "lines: other texts unchanged");

    g_settings.enabled = 0;
    expectText(show(line), BOARDERS_EN, "lines: second subtitle off");
    useSettings(dualSettings(DE, EN));
    expectText(show(line), DUAL("DE", BOARDERS_DE, "EN", BOARDERS_EN), "lines: swapped");
    expectText(showIn(line, "sResponseText"), BOARDERS_DE,
               "lines: Precognition preview in the first language");
    useSettings(dualSettings(FR, IT));
    expectText(show(line), DUAL("FR", BOARDERS_FR, "IT", BOARDERS_IT),
               "lines: languages chosen after the line was stored");

    Settings plain = dualSettings(NO_LANGUAGE, DE);
    plain.showTags = 0;
    plain.useFirstColor = 1;
    colorFromText("#112233", plain.colors[FIRST_TEXT]);
    useSettings(plain);
    expectText(show(line), "<font color='#112233'>" BOARDERS_EN "</font><br>" TEXT_2(BOARDERS_DE),
               "lines: own colour, no tags");

    useSettings(dualSettings(NO_LANGUAGE, DE));
    expectText(show(store(VASCO)), "Vasco", "lines: the same in both languages is shown once");
    expectText(show(store(ENGLISH_ONLY)), "Only in English", "lines: not translated");
    expectText(store(EMPTY), "", "lines: empty");
    expectText(store(UNKNOWN), "", "lines: unknown id");
    line = store(WELCOME);
    useSettings(dualSettings(NO_LANGUAGE, FR));
    expectText(show(line), DUAL("EN", "Welcome, <Alias=Player>.", "DE", "Willkommen, <Alias=Player>."),
               "lines: a tag the game must replace is not taken from a language loaded later");

    startGame("de", dualSettings(NO_LANGUAGE, EN));
    expectText(show(store(BOARDERS)), DUAL("DE", BOARDERS_DE, "EN", BOARDERS_EN), "lines: German game");
    startGame("en", dualSettings(FR, IT));
    expectText(show(store(BOARDERS)), DUAL("FR", BOARDERS_FR, "IT", BOARDERS_IT),
               "lines: two languages besides the game's");
}

static void testFirstStart(void) {
    startGame("de", DEFAULT_SETTINGS);
    expect(g_loadedLanguages[0] == NO_LANGUAGE && g_loadedLanguages[1] == NO_LANGUAGE,
           "first start: no other language is loaded");
    const char *line = store(BOARDERS);
    expectText(show(line), BOARDERS_DE, "first start: the game's own subtitle");
    g_settings.enabled = 1;
    g_menuAvailable = 1;
    expectText(show(line),
               BOARDERS_DE "<br>" TEXT_2("Choose the second subtitle's language: F1, Dual Subtitles"),
               "first start: hint when it is switched on without a language");
    expectText(showIn(line, "sResponseText"), BOARDERS_DE,
               "first start: no hint in the Precognition preview");
    useSettings(dualSettings(NO_LANGUAGE, FR));
    expectText(show(line), DUAL("DE", BOARDERS_DE, "FR", BOARDERS_FR),
               "first start: then a language is chosen");
}

static void testDamagedTables(void) {
    startGame("en", dualSettings(NO_LANGUAGE, DE));
    g_game.entries[0].offset = 0xfffffff0;
    char *packed = storeLine(&g_game, g_game.entries[0].id);
    expect(!packed, "damaged: the game's table");
    Translation t = loadTranslation("Damaged.esm", DE);
    expect(!t.file, "damaged: a translation");
}

// ---- languages.c ----
static void testLanguageChoice(void) {
    static const struct {
        char *game;
        int first, second, shownFirst, shownSecond;
    } CASES[] = {{"en", NO_LANGUAGE, NO_LANGUAGE, EN, NO_LANGUAGE},
                 {"de", NO_LANGUAGE, NO_LANGUAGE, DE, NO_LANGUAGE},
                 {"de", NO_LANGUAGE, EN, DE, EN},
                 {"de", FR, NO_LANGUAGE, FR, NO_LANGUAGE},
                 {"en", FR, IT, FR, IT},
                 {"de", NO_LANGUAGE, DE, DE, NO_LANGUAGE},
                 {"en", DE, DE, DE, NO_LANGUAGE},
                 {"xx", NO_LANGUAGE, DE, EN, DE}}; // a language nobody knows counts as English
    int ok = !DEFAULT_SETTINGS.enabled;
    for (int i = 0; i < (int)COUNT(CASES); i++) {
        Settings s = dualSettings(CASES[i].first, CASES[i].second);
        int first, second;
        g_testLanguage = CASES[i].game;
        chooseLanguages(&s, &first, &second);
        ok &= first == CASES[i].shownFirst && second == CASES[i].shownSecond;
    }
    expect(ok, "languages: the first follows the game, the second is never assumed");
}

// ---- settings.c ----
static int sameSettings(Settings a, Settings b) { // colours as in the file, which has 256 steps for each
    int same = 1;
    for (int i = 0; i < 4; i++) {
        char colorA[8], colorB[8];
        colorToText(colorA, a.colors[i]);
        colorToText(colorB, b.colors[i]);
        same &= !lstrcmpA(colorA, colorB);
    }
    memset(a.colors, 0, sizeof a.colors);
    memset(b.colors, 0, sizeof b.colors);
    return same && !memcmp(&a, &b, sizeof a);
}

static void testSettings(void) {
    DeleteFileW(g_settingsPath);
    g_settingsChanged = 0;
    setUpFiles();
    int created = g_settingsChanged;
    saveSettings();
    g_settingsChanged = 0;
    setUpFiles();
    expect(created && !g_settingsChanged && GetFileAttributesW(g_settingsPath) != INVALID_FILE_ATTRIBUTES,
           "settings: file is created at the first start only");
    expect(sameSettings(g_settings, DEFAULT_SETTINGS), "settings: defaults survive saving");

    Settings changed = {.enabled = 1,
                        .first = ES,
                        .second = PL,
                        .keys = {VK_F10, 'P', '7', VK_PRIOR, VK_LEFT},
                        .showTags = 0,
                        .useFirstColor = 1};
    for (int i = 0; i < 4; i++)
        colorFromText("#0A64FF", changed.colors[i]);
    g_settings = changed;
    saveSettings();
    g_settings = DEFAULT_SETTINGS;
    loadSettings();
    expect(sameSettings(g_settings, changed), "settings: everything is saved and read back");

    iniPut(L"Enabled", "auto"); // what versions before 1.4.4 wrote, and mistakes
    iniPut(L"FirstLanguage", "auto");
    iniPut(L"SecondLanguage", "FR");
    iniPut(L"ToggleKey", "F25");
    iniPut(L"HistoryKey", "p"); // already the freeze key
    iniPut(L"SecondTextColor", "blue");
    loadSettings();
    expect(
        !g_settings.enabled && g_settings.first == NO_LANGUAGE && g_settings.second == FR &&
            !g_settings.keys[TOGGLE_KEY] && !g_settings.keys[HISTORY_KEY] &&
            !memcmp(g_settings.colors[SECOND_TEXT], DEFAULT_SETTINGS.colors[SECOND_TEXT], 3 * sizeof(float)),
        "settings: old and wrong values");
    DeleteFileW(g_settingsPath);
}

static void testKeys(void) {
    g_settings = DEFAULT_SETTINGS;
    setKey(FREEZE_KEY, VK_F6);
    int ok = g_settings.keys[FREEZE_KEY] == VK_F6 && g_settings.keys[TOGGLE_KEY] == 'J';
    setKey(HISTORY_KEY, VK_F6);
    expect(ok && g_settings.keys[HISTORY_KEY] == VK_F6 && !g_settings.keys[FREEZE_KEY] &&
               g_settings.keys[TOGGLE_KEY] == 'J' && g_settings.keys[UP_KEY] == VK_UP,
           "keys: one key cannot do both");
    char name[12];
    keyToText(name, VK_DOWN);
    expect(!lstrcmpA(name, "Down") && keyFromText("pagedown") == VK_NEXT && keyFromText("F10") == VK_F10 &&
               !keyFromText("Upp"),
           "keys: names");
}

// ---- translations made by players ----
static void testTranslations(void) {
    lstrcpyW(g_dataDir, g_folder);
    findInstalledTranslations();
    int turkish = languageFromCode("tr"), ukrainian = languageFromCode("uk");
    int found = g_languageCount == OFFICIAL_LANGUAGES + 2 && turkish >= 0 && ukrainian >= 0;
    expect(found, "translations: found, other files ignored");
    if (!found)
        return;
    expectText(g_languages[turkish].name, "Turkish", "translations: name");
    expectText(g_languages[ukrainian].tag, "UK", "translations: tag");
    findInstalledTranslations();
    expect(g_languageCount == OFFICIAL_LANGUAGES + 2, "translations: added only once");

    startGame("en", dualSettings(NO_LANGUAGE, turkish));
    expectText(show(store(BOARDERS)), DUAL("EN", BOARDERS_EN, "TR", BOARDERS_TR),
               "translations: second subtitle");
    expectText(show(store(WELCOME)), "Welcome, <Alias=Player>.", "translations: a line it does not have");
    startGame("en", DEFAULT_SETTINGS);
    const char *line = store(BOARDERS);
    useSettings(dualSettings(turkish, DE));
    expectText(show(line), DUAL("TR", BOARDERS_TR, "DE", BOARDERS_DE),
               "translations: chosen later, as the first");

    saveSettings();
    loadSettings();
    int kept = g_settings.first == turkish;
    g_languageCount = OFFICIAL_LANGUAGES; // it was uninstalled
    loadSettings();
    expect(kept && g_settings.first == NO_LANGUAGE,
           "translations: choice is saved, and dropped when it is gone");
    DeleteFileW(g_settingsPath);

    for (int i = 0; i < 2 * MAX_LANGUAGES; i++) {
        char code[8];
        wsprintfA(code, "x%d", i);
        addLanguage(code);
    }
    int last = MAX_LANGUAGES - 1;
    expect(g_languageCount == MAX_LANGUAGES && languageFromDigit(languageDigit(last)) == last &&
               languageFromDigit('z') < 0 && languageFromDigit('<') < 0,
           "translations: no more than there is room for");
    g_languageCount = OFFICIAL_LANGUAGES;
    findInstalledTranslations();
}

static void testDocumentsFolder(void) { // translations in Documents\My Games\Starfield\Data
    wchar_t folder[MAX_PATH * 2];
    lstrcpyW(folder, g_folder);
    lstrcatW(folder, L"documents\\");
    CreateDirectoryW(folder, 0);
    lstrcpyW(g_dataDir, folder); // writeFile writes there
    wchar_t strings[MAX_PATH * 3];
    dataPath(strings, L"strings");
    CreateDirectoryW(strings, 0);
    WRITE_TABLE(L"starfield_ru.ILSTRINGS", GERMAN);
    WRITE_TABLE(L"starfield_it.ilstrings", FRENCH); // also in the game's folder, with other lines
    lstrcpyW(g_dataDir, g_folder);

    int before = g_languageCount;
    g_documentsDataDir[0] = 0;
    findInstalledTranslations();
    int ignored = g_languageCount == before;
    lstrcpyW(g_documentsDataDir, folder);
    findInstalledTranslations();
    int russian = languageFromCode("ru");
    expect(ignored && russian >= 0 && g_languageCount == before + 1, "documents: translation found");

    startGame("ru", dualSettings(NO_LANGUAGE, EN));
    expectText(show(store(BOARDERS)), DUAL("RU", BOARDERS_DE, "EN", BOARDERS_EN),
               "documents: game in that language, English second");
    startGame("en", dualSettings(NO_LANGUAGE, russian));
    expectText(show(store(BOARDERS)), DUAL("EN", BOARDERS_EN, "RU", BOARDERS_DE),
               "documents: as the second subtitle");
    startGame("en", dualSettings(NO_LANGUAGE, IT));
    expectText(show(store(BOARDERS)), DUAL("EN", BOARDERS_EN, "IT", BOARDERS_FR),
               "documents: wins over the game's folder");
    g_documentsDataDir[0] = 0;
    g_languageCount = before;
}

static void testUnknownGameLanguage(void) { // its files are somewhere the mod does not look
    int before = g_languageCount, first, second;
    Settings s = dualSettings(NO_LANGUAGE, EN);
    g_testLanguage = "ru";
    chooseLanguages(&s, &first, &second);
    int wasHidden = second == NO_LANGUAGE;
    addGameLanguage();
    chooseLanguages(&s, &first, &second);
    expect(wasHidden && first == before && second == EN && !lstrcmpA(g_languages[first].name, "Russian"),
           "game language: an unknown one is not taken for English");
    g_testLanguage = "";
    addGameLanguage();
    g_testLanguage = "en";
    addGameLanguage();
    expect(g_languageCount == before + 1, "game language: nothing is added for known or empty codes");
    g_languageCount = before;
}

// ---- menu.c: a stand-in for SFSE Menu Framework ----
static char g_page[4000]; // all texts of the page that was drawn last
static const char *g_clicked = "";
static int g_changedList = -1, g_pickedItem; // which list, 0 or 1, and the item picked in it
static int g_listsDrawn;

static void uiText(const char *text, const char *end) {
    (void)end;
    lstrcatA(g_page, text);
    lstrcatA(g_page, "|");
}
static BOOLEAN uiCheckbox(const char *label, u8 *checked) {
    uiText(label, 0);
    if (lstrcmpA(label, g_clicked))
        return 0;
    *checked = !*checked;
    return 1;
}
static BOOLEAN uiCombo(const char *label, int *item, const char *const items[], int count, int height) {
    (void)height;
    uiText(label, 0);
    for (int i = 0; i < count; i++)
        uiText(items[i], 0);
    if (g_listsDrawn++ != g_changedList)
        return 0;
    *item = g_pickedItem;
    return 1;
}
static BOOLEAN uiColor(const char *label, float *color, int flags) {
    (void)color;
    (void)flags;
    uiText(label, 0);
    return 0;
}
static BOOLEAN uiButton(const char *label, Vec2 size) {
    (void)size;
    uiText(label, 0);
    return !lstrcmpA(label, g_clicked);
}
static void uiSameLine(float offset, float spacing) {
    (void)offset;
    (void)spacing;
}
static void uiSeparator(void) {
}
static void uiPushColor(int what, Vec4 color) {
    (void)what;
    (void)color;
}
static void uiPopColor(int count) {
    (void)count;
}

static const char *draw(void) {
    g_page[0] = 0;
    g_listsDrawn = 0;
    drawPage();
    return g_page;
}

static void click(const char *label) {
    g_clicked = label;
    draw();
    g_clicked = "";
}

static void pick(int list, int item) { // items count from 0
    g_changedList = list;
    g_pickedItem = item;
    draw();
    g_changedList = -1;
}

static int shows(int first, int second) {
    int a, b;
    chooseLanguages(&g_settings, &a, &b);
    return a == first && b == second;
}

static void testMenu(void) {
    g_ui.igCheckbox = uiCheckbox;
    g_ui.igCombo = uiCombo;
    g_ui.igColorEdit3 = uiColor;
    g_ui.igText = uiText;
    g_ui.igButton = uiButton;
    g_ui.igSameLine = uiSameLine;
    g_ui.igSeparator = uiSeparator;
    g_ui.igPushColor = uiPushColor;
    g_ui.igPopColor = uiPopColor;
    g_testLanguage = "en";

    g_settings = DEFAULT_SETTINGS;
    g_settingsChanged = 0;
    draw();
    expect(!g_settingsChanged, "menu: only looking changes nothing");
    click("Show second subtitle");
    int ok = g_settings.enabled && g_settingsChanged;
    click("Show second subtitle");
    expect(ok && !g_settings.enabled, "menu: second subtitle on and off");

    g_settings = dualSettings(NO_LANGUAGE, DE);
    g_settings.enabled = 0;
    pick(1, FR);
    expect(shows(EN, FR) && g_settings.first == NO_LANGUAGE && g_settings.enabled,
           "menu: choosing the second language also shows it");
    pick(0, FR);
    expect(shows(FR, EN), "menu: choosing the other one's language swaps");
    click("Swap first and second");
    expect(shows(EN, FR), "menu: swap button");
    click("Reset to defaults");
    expect(!memcmp(&g_settings, &DEFAULT_SETTINGS, sizeof g_settings), "menu: reset");

    // without a second language the list has one more item in front
    g_settingsChanged = 0;
    pick(1, 1 + EN);
    ok = shows(EN, NO_LANGUAGE) && !g_settingsChanged && countOf(draw(), "already the language") &&
         countOf(g_page, "Choose a language");
    pick(1, 1 + DE);
    draw();
    expect(ok && shows(EN, DE) && !countOf(g_page, "already") && !countOf(g_page, "Choose a language"),
           "menu: the first subtitle's language is refused as second");

    static const char OTHER_FONT[] = "need the game itself in that language",
                      TRANSLATION[] = "not part of the game",
                      COPY[] = "copy fontconfig_tr.txt and name the copy fontconfig_en.txt";
    ok = !countOf(g_page, OTHER_FONT) && !countOf(g_page, TRANSLATION);
    pick(1, languageFromCode("ja"));
    draw();
    ok &= countOf(g_page, OTHER_FONT) == 1 && !countOf(g_page, TRANSLATION);
    pick(1, languageFromCode("tr"));
    draw();
    ok &= !countOf(g_page, OTHER_FONT) && countOf(g_page, TRANSLATION) == 1 && countOf(g_page, COPY) == 1;
    expect(ok && shows(EN, languageFromCode("tr")), "menu: notes about missing letters");
    g_testLanguage = "tr";
    pick(1, EN);
    draw();
    ok = !countOf(g_page, TRANSLATION) && !countOf(g_page, "copy fontconfig");
    g_testLanguage = "ja";
    g_settings = dualSettings(NO_LANGUAGE, languageFromCode("tr"));
    draw();
    ok &= countOf(g_page, TRANSLATION) == 1 && !countOf(g_page, "copy fontconfig");
    g_testLanguage = "en";
    expect(ok, "menu: the font is only to be copied when that helps");

    void *addTask = g_freeze.addTask, *registerPanel = g_panel.RegisterHudElement;
    g_settings = dualSettings(NO_LANGUAGE, languageFromCode("tr"));
    draw();
    ok = !countOf(g_page, "Glyph coverage"); // there is no history yet
    g_freeze.addTask = (void *)draw;
    g_panel.RegisterHudElement = (void *)draw;
    draw();
    ok &= countOf(g_page, "Glyph coverage") == 1;
    g_settings = dualSettings(NO_LANGUAGE, DE);
    draw();
    ok &= !countOf(g_page, "Glyph coverage");
    g_freeze.addTask = addTask;
    g_panel.RegisterHudElement = registerPanel;
    expect(ok, "menu: note about letters in the history");
}

// ---- freeze.c: stand-ins for the game's objects ----
#define PAUSE_COUNTER 0x4b4 // any position would do
static u8 g_uiObject[0x600], *g_uiPointer = g_uiObject;
static u8 g_mainObject[0x500], *g_mainPointer = g_mainObject;
static LONG *const g_pausing = (LONG *)(g_uiObject + PAUSE_COUNTER);
static int g_pauses, g_resumes, g_wrongName, g_updates;
static const char *g_openMenu = "";
static void *g_updated;

static void gamePause(void *ui, void *menuName, u64 on) {
    *(LONG *)((u8 *)ui + PAUSE_COUNTER) += (u8)on ? 1 : -1;
    g_pauses += (u8)on != 0;
    g_resumes += (u8)on == 0;
    g_wrongName |= lstrcmpA(*(char **)menuName, "Console") != 0;
}
static u8 gameIsMenuOpen(void *ui, void *menuName) {
    (void)ui;
    return !lstrcmpA(*(char **)menuName, g_openMenu);
}
static void *gameInternName(void *to, const char *text) {
    *(const char **)to = text;
    return to;
}
static void runTask(Task *task) { // SFSE runs it later on the main thread
    task->functions[0](task);
    task->functions[1](task);
}
static void gameUpdateSubtitles(void *self) {
    g_updates++;
    g_updated = self;
}

static void testFreezeKey(void) {
    g_freeze.game = &g_mainPointer;
    g_freeze.ui = &g_uiPointer;
    g_freeze.pauseCounter = PAUSE_COUNTER;
    g_freeze.pause = gamePause;
    g_freeze.isMenuOpen = gameIsMenuOpen;

    setFrozen(1);
    expect(!g_frozen && !g_pauses, "freeze: nothing happens without SFSE's task queue");
    g_freeze.addTask = runTask;
    setFrozen(1);
    watchFreeze();
    int ok = g_frozen && *g_pausing == 1 && g_pauses == 1;
    setFrozen(0);
    expect(ok && !g_frozen && !*g_pausing && g_resumes == 1, "freeze: on and off");

    *g_pausing = 1;
    setFrozen(1);
    expect(!g_frozen && *g_pausing == 1 && !g_wantFrozen, "freeze: ignored while a menu pauses the game");
    *g_pausing = 0;
    ok = 1;
    static const char *const REFUSED[] = {"MainMenu", "LoadingMenu", "ChargenMenu", "TextInputMenu"};
    for (int i = 0; i < (int)COUNT(REFUSED); i++) {
        g_openMenu = REFUSED[i];
        setFrozen(1);
        ok &= !g_frozen && !*g_pausing && !g_wantFrozen;
    }
    g_openMenu = "";
    expect(ok, "freeze: ignored in menus where it would get in the way");

    setFrozen(1);
    ++*g_pausing;
    watchFreeze();
    expect(!g_frozen && *g_pausing == 1, "freeze: ends when a menu opens");
    *g_pausing = 0;
    setFrozen(1);
    *g_pausing = 0; // the game ended the pause itself ...
    g_resumes++;
    watchFreeze();
    expect(!g_frozen && !*g_pausing, "freeze: ... and the mod follows");
    setFrozen(1);
    onMessage(&(SFSEMessage){"SFSE", SFSE_BEFORE_LOADING_SAVE, 0, 0});
    expect(!g_frozen && !*g_pausing, "freeze: ends before a save is loaded");
    for (int i = 0; i < 4; i++)
        setFrozen(i < 2);
    expect(!*g_pausing && g_pauses == g_resumes && !g_wrongName, "freeze: every pause is undone once");
    g_uiPointer = 0;
    setFrozen(1);
    expect(!g_frozen && !g_wantFrozen, "freeze: safe before the game exists");
    g_uiPointer = g_uiObject;
}

static void testToggleKey(void) {
    static const char *const REFUSED[] = {"Console",   "TextInputMenu", "ChargenMenu",
                                          "PauseMenu", "DataMenu",      "InventoryMenu"};
    int ok = 1;
    g_settings = DEFAULT_SETTINGS;
    g_settingsChanged = 0;
    for (int i = 0; i < (int)COUNT(REFUSED); i++) {
        g_openMenu = REFUSED[i];
        onToggleKey();
        ok &= !g_settings.enabled && !g_settingsChanged;
    }
    expect(ok, "toggle key: ignored in menus and while a text is typed");
    g_openMenu = "";
    *g_pausing = 1;
    onToggleKey();
    *g_pausing = 0;
    expect(!g_settings.enabled, "toggle key: ignored in any other menu that pauses the game");
    g_openMenu = "DialogueMenu";
    onToggleKey();
    ok = g_settings.enabled && g_settingsChanged;
    g_openMenu = "";
    onToggleKey();
    expect(ok && !g_settings.enabled, "toggle key: on and off");
    setFrozen(1);
    onToggleKey();
    expect(g_frozen && g_settings.enabled, "toggle key: works while the game is frozen");
    setFrozen(0);
    g_uiPointer = 0;
    onToggleKey();
    g_uiPointer = g_uiObject;
    expect(!g_settings.enabled, "toggle key: safe before the game exists");
    g_freeze.addTask = 0;
    onToggleKey();
    g_freeze.addTask = runTask;
    expect(g_settings.enabled, "toggle key: works without SFSE's task queue");
}

static void testHeldSubtitles(void) {
    static const u8 UNDO[] = {0x41, 0x5f, 0x41, 0x5e, 0x41, 0x5d, 0x41, 0x5c, 0x5f, 0x5e, 0x5b, 0x5d}; // pops
    g_freeze.subtitleUpdate = standIn(SIG_SUBTITLE_UPDATE, 16, UNDO, sizeof UNDO, gameUpdateSubtitles);
    expect(hookSubtitleUpdate(), "held subtitles: update hooked");
    SubtitleUpdateFn update = (SubtitleUpdateFn)g_freeze.subtitleUpdate;
    u8 *menuPaused = g_mainObject + MENU_PAUSED;
    int self;

    update(&self);
    *menuPaused = 1;
    update(&self);
    expect(g_updates == 2 && g_updated == &self, "held subtitles: the game's own pauses are left alone");
    *menuPaused = 0;
    setFrozen(1);
    update(&self);
    *menuPaused = 1;
    update(&self);
    int ok = g_updates == 2;
    setFrozen(0);
    update(&self); // the rest of the frame in which the game continues
    expect(ok && g_updates == 2, "held subtitles: no update while frozen");
    *menuPaused = 0;
    update(&self);
    expect(g_updates == 3, "held subtitles: updates go on afterwards");

    setFrozen(1);
    *menuPaused = 1;
    update(&self);
    ++*g_pausing;
    watchFreeze();
    update(&self);
    expect(g_updates == 4 && *g_pausing == 1 && !g_frozen,
           "held subtitles: a menu that opens gets its update");
    *g_pausing = 0;
    *menuPaused = 0;
}

// ---- history.c and the conversation panel ----
static int g_windows, g_scrolls;
static void uiVec(Vec2 a, int when, Vec2 b) {
    (void)a, (void)when, (void)b;
}
static void uiSize(Vec2 a, int when) {
    (void)a, (void)when;
}
static void uiFloat(float f) {
    (void)f;
}
static void uiScroll(float f) {
    (void)f;
    g_scrolls++;
}
static BOOLEAN uiBegin(const char *title, u8 *open, int flags) {
    (void)title, (void)open, (void)flags;
    g_windows++;
    return 1;
}
static void uiNothing(void) {
}
static Viewport *uiViewport(void) {
    static Viewport screen = {.size = {1920, 1080}};
    return &screen;
}
static float g_scrollY = 1000, g_alpha;
static void uiPushVar(int what, float value) {
    (void)what;
    g_alpha = value;
}
static BOOLEAN uiBeginChild(const char *id, Vec2 size, int childFlags, int flags) {
    (void)id, (void)size, (void)childFlags, (void)flags;
    return 1;
}
static float uiGetScroll(void) {
    return g_scrollY;
}
static void uiSetScroll(float y) {
    g_scrollY = y;
}
static const char *panelWith(int keyIsHeld, int direction) { // one frame
    g_page[0] = 0;
    showPanel(keyIsHeld, direction);
    return g_page;
}
static const char *panel(void) {
    return panelWith(0, 0);
}

static long long uiRegister(void (*drawIt)(void)) {
    (void)drawIt;
    return 1;
}

static void testHistory(void) {
    static const u8 UNDO[] = {0x41, 0x5f, 0x41, 0x5e, 0x41, 0x5d, 0x41, 0x5c, 0x5f, 0x5e, 0x5b, 0x5d}; // pops
    g_freeze.subtitleUpdate = standIn(SIG_SUBTITLE_UPDATE, 16, UNDO, sizeof UNDO, gameUpdateSubtitles);
    expect(hookSubtitleUpdate(), "history: update hooked");
    SubtitleUpdateFn update = (SubtitleUpdateFn)g_freeze.subtitleUpdate;
    g_panel.igSetNextWindowPos = uiVec;
    g_panel.igSetNextWindowSize = uiSize;
    g_panel.igSetNextWindowBgAlpha = g_panel.igPushTextWrapPos = uiFloat;
    g_panel.igSetScrollHereY = uiScroll;
    g_panel.igBegin = uiBegin;
    g_panel.igEnd = g_panel.igPopTextWrapPos = uiNothing;
    g_panel.igGetMainViewport = uiViewport;
    g_panel.igEndChild = uiNothing;
    g_panel.igBeginChild = uiBeginChild;
    g_panel.igPushStyleVar = uiPushVar;
    g_panel.igPopStyleVar = uiPopColor;
    g_panel.igGetScrollY = uiGetScroll;
    g_panel.igSetScrollY = uiSetScroll;
    g_settings = dualSettings(NO_LANGUAGE, DE);
    g_testLanguage = "en";

    static const char SUBTITLE[] = "sSubtitleText";
    static const char LINE[] = "Hello <i>there</i>" MARK "00000000101'>Hallo du</font>";
    rememberLine(SUBTITLE, LINE);
    expect(!eachRememberedLine(0), "history: nothing outside a conversation");
    g_openMenu = "DialogueMenu";
    update(0);
    rememberLine(SUBTITLE, LINE);
    rememberLine(SUBTITLE, LINE);
    rememberLine(SUBTITLE, "Vasco");
    rememberLine(SUBTITLE, "");
    rememberLine("sResponseText", LINE);
    rememberLine("sName", "A name");
    expect(eachRememberedLine(0) == 2, "history: subtitles only, each once");
    expect(!*panel() && !g_windows, "history: no panel while the game runs");
    setFrozen(1);
    update(0);
    expectText(panel(), "[H] Conversation history|", "history: only the title at first");
#define TITLE "[H] Conversation history   [Up]   [Down]|"
    expectText(panelWith(1, 0), TITLE "[EN]|Hello there|[DE]|Hallo du||[EN]|Vasco||",
               "history: opened by its key");
    panelWith(1, 0);
    expect(countOf(panel(), "Vasco") == 1 && g_scrolls == 1 && g_scrollY == 1000,
           "history: starts at the end, and a held key counts once");
    Sleep(50);
    panelWith(0, -1);
    float up = g_scrollY;
    Sleep(50);
    panelWith(0, 1);
    expect(up < 1000 && g_scrollY > up, "history: scrolls up and down");
    panelWith(1, 0);
    expect(!countOf(panel(), "Vasco"), "history: closed by its key");
    panelWith(1, 0);
    g_gameLanguageCode = &g_testLanguage;
    g_testLanguage = "de";
    expect(countOf(panel(), "Gesprächsverlauf") == 1, "history: title in the game's language");
    g_testLanguage = "en";
    g_waitingForKey = HISTORY_KEY; // a key is being chosen, and is still held afterwards
    g_page[0] = 0;
    drawPanel();
    int stayedOpen = countOf(g_page, "Vasco");
    g_waitingForKey = -1;
    expect(stayedOpen == 1 && countOf(panelWith(1, 0), "Vasco") == 1,
           "history: choosing a key does not close it");
    panel();
    Text markup = {(const u8 *)"Stop.<br>Who <i>goes</i> there? 1 < 2", 37, EN};
    char *plain = withoutMarkup(&markup);
    expectText(plain, "Stop.\nWho goes there? 1 < 2", "history: line breaks, and a sign that is not a tag");
    memFree(plain);
    draw();
    expect(!countOf(g_page, "history"), "menu: nothing about the history without a panel");
    g_panel.RegisterHudElement = uiRegister;
    draw();
    expect(countOf(g_page, "Show second subtitle|Show conversation history while the game is frozen|") == 1 &&
               countOf(g_page, "H###key2|") == 1 && countOf(g_page, "Up###key3|") == 1 &&
               countOf(g_page, "Down###key4|") == 1,
           "menu: history at the top, and its three keys");
    click("Remove###clear3");
    expect(!g_settings.keys[UP_KEY] && g_settings.keys[DOWN_KEY] == VK_DOWN,
           "menu: a key of the history removed");
    g_settings.keys[HISTORY_KEY] = VK_F6;
    expect(countOf(panel(), "[F6] Conversation history   [Down]|") == 1,
           "history: title names the chosen keys");
    g_settings.keys[HISTORY_KEY] = 'H';
    g_settings.keys[UP_KEY] = VK_UP;
    g_settings.enabled = 0;
    expectText(panel(), TITLE "[EN]|Hello there||[EN]|Vasco||", "history: second subtitle off");
    // the answers: two are offered, twice with the same numbers, and one is chosen
    rememberChoice(7, "Old answer");
    rememberChoice(7, LINE);
    rememberChoice(8, "Goodbye");
    g_settings.enabled = 1;
    expect(eachRememberedLine(0) == 2, "history: what could be chosen is not shown");
    rememberAnswer(9);
    rememberAnswer(7);
    expect(eachRememberedLine(0) == 3 && countOf(panel(), ">|[EN]|Hello there|>|[DE]|Hallo du||") == 1,
           "history: the chosen answer");
    g_settings.showHistory = 0;
    expect(!*panel(), "history: can be turned off");
    g_settings.showHistory = 1;
    int scrolls = g_scrolls;
    expect(countOf(panel(), "Vasco") == 1 && g_scrolls == scrolls + 1 && g_alpha < 0.1f,
           "history: still open the next time, at the newest line");
    panel();
    expect(g_scrolls == scrolls + 1 && g_alpha == 1, "history: visible from the second frame on");
    setFrozen(0);
    expect(!*panel(), "history: gone when the game continues");
    static char line[20000]; // long, because the heap counts small blocks in groups
    memset(line, '.', sizeof line - 1);
    for (int i = 0; i < 2 * MAX_LINES; i++) {
        wsprintfA(line, "%d", i);
        line[lstrlenA(line)] = ' ';
        rememberLine(SUBTITLE, line);
    }
    char oldest[8], newest[8];
    wsprintfA(oldest, "%d ", MAX_LINES);
    wsprintfA(newest, "%d ", 2 * MAX_LINES - 1);
    expect(eachRememberedLine(0) == MAX_LINES && !memcmp(g_lines[0].text, oldest, lstrlenA(oldest)) &&
               !memcmp(g_lines[MAX_LINES - 1].text, newest, lstrlenA(newest)),
           "history: the oldest lines make room");
    u32 before = heapBlocks();
    g_openMenu = "";
    update(0);
    expect(!eachRememberedLine(0) && heapBlocks() <= before - MAX_LINES && !findChoice(7),
           "history: empty and freed after the conversation");
}

void start(void) {
    int count;
    wchar_t **arguments = CommandLineToArgvW(GetCommandLineW(), &count);
    if (count != 2) {
        say("Usage: unit.exe <empty folder\\>\n");
        ExitProcess(2);
    }
    testSettings(); // first: setUpFiles sets the data folder to that of the program
    lstrcpynW(g_folder, arguments[1], MAX_PATH);
    lstrcpyW(g_dataDir, g_folder);
    writeTestFiles();

    testSignatures();
    testArchives();
    expect(hookStandIns(gameSend), "hooks installed");
    testLines();
    testFirstStart();
    testDamagedTables();
    testLanguageChoice();
    testKeys();
    testTranslations();
    testDocumentsFolder();
    testUnknownGameLanguage();
    testMenu();
    startGame("en", dualSettings(NO_LANGUAGE, DE));
    testManyThreads(&g_game);
    testLeaks(&g_game);
    g_assignString = gameInternName; // the freeze key only uses names of menus
    testFreezeKey();
    testToggleKey();
    testHeldSubtitles();
    testHistory();
    say("%d failed\n", g_failures);
    ExitProcess(g_failures != 0);
}
