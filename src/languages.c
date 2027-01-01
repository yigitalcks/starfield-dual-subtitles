#include "languages.h"
#include "memory.h"

char **g_gameLanguageCode;
static int g_searched;

// A game setting is {vtable, value, default value, name}, 8 bytes each. It is found through its name.
// When an ini file changes a text setting, the game gives it a new copy of its name that starts with a
// capital S ("SLanguage:General"). That copy lies on the heap, not among the constants.
void *findGameSetting(u8 *module, const char *name) {
    u8 *constants, *variables, *nameAt = 0;
    size_t constantsSize, variablesSize;
    u32 length = lstrlenA(name) + 1;
    if (!findSection(module, ".rdata", &constants, &constantsSize) ||
        !findSection(module, ".data", &variables, &variablesSize))
        return 0;

    for (size_t i = 1; i + length <= constantsSize; i++)
        if (constants[i] == (u8)name[0] && !constants[i - 1] && !memcmp(constants + i, name, length)) {
            nameAt = constants + i;
            break;
        }
    if (!nameAt)
        return 0;

    // The normal case: a variable that points to the name.
    for (size_t i = 0x18; i + 8 <= variablesSize; i += 8)
        if (*(u8 **)(variables + i) == nameAt)
            return variables + i - 0x10;

    // Changed by an ini file: compare the names of everything that looks like a setting.
#define IS_CONSTANT(p) ((p) >= constants && (p) < constants + constantsSize)
    if (name[0] != 's' || length > 64)
        return 0;
    for (size_t i = 0x18; i + 8 <= variablesSize; i += 8) {
        u8 **setting = (u8 **)(variables + i - 0x18);
        if (!IS_CONSTANT(setting[0]) || !IS_CONSTANT(setting[2]) || !setting[1] || !setting[3] ||
            IS_CONSTANT(setting[3]))
            continue;
        char copy[64];
        SIZE_T got; // ReadProcessMemory fails instead of crashing when this is no pointer after all
        if (ReadProcessMemory(GetCurrentProcess(), setting[3], copy, length, &got) && got == length &&
            copy[0] == 'S' && !memcmp(copy + 1, name + 1, length - 1))
            return setting + 1;
    }
    return 0;
}

int gameLanguage(void) {
    int language = g_gameLanguageCode && *g_gameLanguageCode ? languageFromCode(*g_gameLanguageCode) : 0;
    return language < 0 ? 0 : language;
}

// Without this, a game in Russian whose files were not found would count as English, and English could not be
// chosen as the second subtitle.
void addGameLanguage(void) {
    if (g_gameLanguageCode && *g_gameLanguageCode && addLanguage(*g_gameLanguageCode))
        logLine("The game is set to a language without known files: %s", *g_gameLanguageCode);
}

NOINLINE void findGameLanguage(void) {
    if (g_searched)
        return;
    g_searched = 1;
    g_gameLanguageCode = findGameSetting((u8 *)GetModuleHandleW(0), "sLanguage:General");
    addGameLanguage();
    if (g_gameLanguageCode)
        logLine("The game's subtitles are in %s", g_languages[gameLanguage()].name);
    else
        logLine("The game's language setting was not found, assuming English");
}

void chooseLanguages(const Settings *s, int *first, int *second) {
    *first = s->first >= 0 ? s->first : gameLanguage();
    *second = s->second != *first ? s->second : NO_LANGUAGE;
}

void languagesToLoad(const Settings *s, int languages[2]) {
    int game = gameLanguage(), first, second;
    chooseLanguages(s, &first, &second);
    languages[0] = first != game ? first : second;
    languages[1] = first != game && second != game ? second : NO_LANGUAGE;
}
