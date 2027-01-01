// The user's settings and the file they are kept in (Documents\My Games\Starfield\SFSE\DualSubtitles.ini).
#pragma once
#include "common.h"

#define NO_LANGUAGE -1 // not chosen: the first subtitle follows the game, the second one has no language
#define OFFICIAL_LANGUAGES 9
#define MAX_LANGUAGES 32 // at most 36: a packed line has one digit (0-9, a-z) for the language

typedef struct {
    char code[9];  // as in the game's file names: "en", "de", ...
    char tag[9];   // shown in front of a subtitle: "EN", "DE", ...
    char name[32]; // shown on the settings page
    int ownFont;   // the game has its letters only when the game itself is in this language
} Language;

// The official languages, followed by those of installed translations. The game's own language may be
// added when it loads its first table; after that the list is fixed.
extern Language g_languages[MAX_LANGUAGES];
extern int g_languageCount;
int languageFromCode(const char *code); // position in the list above, or -1
int addLanguage(const char *code);      // 0 = already known, not a language code, or no room

enum { FIRST_TAG, FIRST_TEXT, SECOND_TAG, SECOND_TEXT }; // positions in Settings.colors

enum { TOGGLE_KEY, FREEZE_KEY, HISTORY_KEY, UP_KEY, DOWN_KEY, KEY_COUNT }; // positions in Settings.keys

typedef struct {
    int enabled;         // show the second subtitle
    int first, second;   // languages, or NO_LANGUAGE
    int keys[KEY_COUNT]; // virtual key codes, 0 = no key
    int showTags;        // [EN] and [DE] in front of the lines
    int useFirstColor;   // colour the text of the first subtitle too
    int showHistory;     // show the conversation so far while the game is frozen
    float colors[4][3];  // red, green, blue from 0 to 1
} Settings;

extern const Settings DEFAULT_SETTINGS;

// g_lock guards the settings and the tables of tables.h. It is only held for a moment.
extern SRWLOCK g_lock;
extern Settings g_settings;
extern volatile LONG g_settingsChanged; // 1 = still has to be saved
extern wchar_t g_settingsPath[MAX_PATH * 2];

void loadSettings(void);
void saveSettings(void);

void colorToText(char *text, const float *color);  // "#RRGGBB", needs 8 characters
int colorFromText(const char *text, float *color); // 0 = not a colour, which is then left unchanged
void keyToText(char *text, int key);               // "J", "F10", "Up" or "None"; needs 12 characters
int keyFromText(const char *text);                 // A-Z, 0-9, F1-F24, Up, Down, ...; anything else = 0
