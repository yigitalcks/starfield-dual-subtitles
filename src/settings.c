#include "settings.h"

Language g_languages[MAX_LANGUAGES] = {{"en", "EN", "English"},
                                       {"de", "DE", "German"},
                                       {"fr", "FR", "French"},
                                       {"es", "ES", "Spanish"},
                                       {"it", "IT", "Italian"},
                                       {"pl", "PL", "Polish"},
                                       {"ptbr", "PT", "Portuguese (Brazil)"},
                                       {"ja", "JA", "Japanese", 1},
                                       {"zhhans", "ZH", "Chinese (Simplified)", 1}};
int g_languageCount = OFFICIAL_LANGUAGES;

// Names for languages that the game does not have. Any other code works too, but is shown as it is.
static const char *const OTHER_NAMES[][2] = {
    {"ar", "Arabic"},     {"bg", "Bulgarian"}, {"cs", "Czech"},      {"da", "Danish"},
    {"el", "Greek"},      {"et", "Estonian"},  {"fa", "Persian"},    {"fi", "Finnish"},
    {"hr", "Croatian"},   {"hu", "Hungarian"}, {"id", "Indonesian"}, {"ko", "Korean"},
    {"lt", "Lithuanian"}, {"lv", "Latvian"},   {"nl", "Dutch"},      {"no", "Norwegian"},
    {"ro", "Romanian"},   {"ru", "Russian"},   {"sk", "Slovak"},     {"sr", "Serbian"},
    {"sv", "Swedish"},    {"th", "Thai"},      {"tr", "Turkish"},    {"uk", "Ukrainian"},
    {"vi", "Vietnamese"}};

const Settings DEFAULT_SETTINGS = {
    .enabled = 0,
    .first = NO_LANGUAGE,
    .second = NO_LANGUAGE,
    .keys =
        {[TOGGLE_KEY] = 'J', [FREEZE_KEY] = 'U', [HISTORY_KEY] = 'H', [UP_KEY] = VK_UP, [DOWN_KEY] = VK_DOWN},
    .showTags = 1,
    .useFirstColor = 0,
    .showHistory = 1,
    .colors = {[FIRST_TAG] = {0.878f, 0.627f, 0.251f},
               [FIRST_TEXT] = {0.827f, 0.827f, 0.827f},
               [SECOND_TAG] = {0.353f, 0.663f, 1.0f},
               [SECOND_TEXT] = {0.353f, 0.663f, 1.0f}},
};

SRWLOCK g_lock = SRWLOCK_INIT;
Settings g_settings;
volatile LONG g_settingsChanged;
wchar_t g_settingsPath[MAX_PATH * 2];

int languageFromCode(const char *code) {
    for (int i = 0; i < g_languageCount; i++)
        if (!lstrcmpiA(code, g_languages[i].code))
            return i;
    return -1;
}

int addLanguage(const char *code) {
    int length = lstrlenA(code);
    if (length < 2 || length > 8 || g_languageCount == MAX_LANGUAGES || languageFromCode(code) >= 0)
        return 0;
    Language added;
    memset(&added, 0, sizeof added);
    for (int i = 0; i < length; i++) {
        char lower = code[i] >= 'A' && code[i] <= 'Z' ? code[i] + 32 : code[i];
        int isLetter = lower >= 'a' && lower <= 'z';
        if (!isLetter && !(lower >= '0' && lower <= '9'))
            return 0;
        added.code[i] = lower;
        added.tag[i] = isLetter ? lower - 32 : lower;
    }
    lstrcpyA(added.name, added.tag);
    for (int i = 0; i < (int)COUNT(OTHER_NAMES); i++)
        if (!lstrcmpA(added.code, OTHER_NAMES[i][0]))
            lstrcpyA(added.name, OTHER_NAMES[i][1]);
    g_languages[g_languageCount++] = added;
    return 1;
}

// ---- colours and keys as text ----
static int toByte(float f) {
    int v = (int)(f * 255.0f + 0.5f);
    return v < 0 ? 0 : v > 255 ? 255 : v;
}

void colorToText(char *text, const float *color) {
    wsprintfA(text, "#%02X%02X%02X", toByte(color[0]), toByte(color[1]), toByte(color[2]));
}

int colorFromText(const char *text, float *color) {
    u32 value = 0;
    int digits = 0;
    if (*text++ != '#')
        return 0;
    for (; *text; text++, digits++) {
        char lower = *text | 32;
        int digit = *text >= '0' && *text <= '9'   ? *text - '0'
                    : lower >= 'a' && lower <= 'f' ? lower - 'a' + 10
                                                   : -1;
        if (digit < 0 || digits > 5)
            return 0;
        value = value << 4 | (u32)digit;
    }
    if (digits != 6)
        return 0;
    color[0] = (float)(value >> 16) / 255.0f;
    color[1] = (float)(value >> 8 & 255) / 255.0f;
    color[2] = (float)(value & 255) / 255.0f;
    return 1;
}

static const char *const NAMED_KEYS[] = {"PageUp", "PageDown", "End", "Home", "Left", "Up", "Right", "Down"};
#define FIRST_NAMED_KEY VK_PRIOR // the codes of these keys follow each other in this order

int keyFromText(const char *text) {
    for (int i = 0; i < (int)COUNT(NAMED_KEYS); i++)
        if (!lstrcmpiA(text, NAMED_KEYS[i]))
            return FIRST_NAMED_KEY + i;
    char c = text[0];
    if (c >= 'a' && c <= 'z')
        c -= 32;
    if (c && !text[1] && ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')))
        return c; // letters and digits are their own key codes
    if (c == 'F') {
        int n = 0;
        for (text++; *text >= '0' && *text <= '9' && n < 100; text++)
            n = n * 10 + *text - '0';
        if (!*text && n >= 1 && n <= 24)
            return VK_F1 + n - 1;
    }
    return 0;
}

void keyToText(char *text, int key) {
    if (key >= VK_F1 && key <= VK_F1 + 23)
        wsprintfA(text, "F%d", key - VK_F1 + 1);
    else if (key >= FIRST_NAMED_KEY && key < FIRST_NAMED_KEY + (int)COUNT(NAMED_KEYS))
        lstrcpyA(text, NAMED_KEYS[key - FIRST_NAMED_KEY]);
    else if (key) {
        text[0] = (char)key;
        text[1] = 0;
    } else
        lstrcpyA(text, "None");
}

// ---- the settings file ----
static const wchar_t *const COLOR_KEYS[] = {L"FirstNameColor", L"FirstTextColor", L"SecondNameColor",
                                            L"SecondTextColor"}; // same order as Settings.colors

static const wchar_t *const KEY_KEYS[] = {L"ToggleKey", L"FreezeKey", L"HistoryKey", L"ScrollUpKey",
                                          L"ScrollDownKey"}; // same order as Settings.keys

static void iniGet(const wchar_t *key, char *value, int size) { // empty when the key is missing
    wchar_t wide[64];
    GetPrivateProfileStringW(L"General", key, L"", wide, 64, g_settingsPath);
    int i = 0;
    for (; wide[i] && i < size - 1; i++)
        value[i] = wide[i] < 128 ? (char)wide[i] : '?';
    value[i] = 0;
}

static void iniPut(const wchar_t *key, const char *value) {
    wchar_t wide[64];
    int i = 0;
    for (; value[i] && i < 63; i++)
        wide[i] = value[i];
    wide[i] = 0;
    WritePrivateProfileStringW(L"General", key, wide, g_settingsPath);
}

NOINLINE void loadSettings(void) {
    Settings s = DEFAULT_SETTINGS;
    char value[64];
    iniGet(L"Enabled", value, 64);
    s.enabled = value[0] == '1';
    iniGet(L"FirstLanguage", value, 64);
    if (value[0])
        s.first = languageFromCode(value); // anything but a language = not chosen
    iniGet(L"SecondLanguage", value, 64);
    if (value[0])
        s.second = languageFromCode(value);
    for (int i = 0; i < KEY_COUNT; i++) {
        iniGet(KEY_KEYS[i], value, 64);
        if (value[0])
            s.keys[i] = keyFromText(value);
        for (int k = 0; k < i; k++)
            if (s.keys[k] == s.keys[i]) // one key cannot do both
                s.keys[i] = 0;
    }
    iniGet(L"ShowNames", value, 64);
    if (value[0])
        s.showTags = value[0] != '0';
    iniGet(L"UseFirstTextColor", value, 64);
    if (value[0])
        s.useFirstColor = value[0] != '0';
    iniGet(L"ShowHistory", value, 64);
    if (value[0])
        s.showHistory = value[0] != '0';
    for (int i = 0; i < 4; i++) {
        iniGet(COLOR_KEYS[i], value, 64);
        colorFromText(value, s.colors[i]);
    }
    g_settings = s;
}

NOINLINE void saveSettings(void) {
    AcquireSRWLockShared(&g_lock);
    Settings s = g_settings;
    ReleaseSRWLockShared(&g_lock);
    char value[64];
    iniPut(L"Enabled", s.enabled ? "1" : "0");
    iniPut(L"FirstLanguage", s.first < 0 ? "" : g_languages[s.first].code);
    iniPut(L"SecondLanguage", s.second < 0 ? "" : g_languages[s.second].code);
    for (int i = 0; i < KEY_COUNT; i++) {
        keyToText(value, s.keys[i]);
        iniPut(KEY_KEYS[i], value);
    }
    iniPut(L"ShowNames", s.showTags ? "1" : "0");
    iniPut(L"UseFirstTextColor", s.useFirstColor ? "1" : "0");
    iniPut(L"ShowHistory", s.showHistory ? "1" : "0");
    for (int i = 0; i < 4; i++) {
        colorToText(value, s.colors[i]);
        iniPut(COLOR_KEYS[i], value);
    }
}
