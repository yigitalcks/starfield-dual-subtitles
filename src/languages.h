// Which languages are shown, and which of them have to be loaded.
#pragma once
#include "settings.h"

extern char **g_gameLanguageCode; // the game's own setting, such as "de"; 0 when it was not found
void findGameLanguage(void);      // searches for it once
void addGameLanguage(void);       // makes it known when it is neither official nor an installed translation
int gameLanguage(void);           // English when it is unknown

// The two languages to show. The second is NO_LANGUAGE when it was not chosen or is the same as the first.
void chooseLanguages(const Settings *s, int *first, int *second);
// The languages to load besides the game's own text (NO_LANGUAGE = nothing to load).
void languagesToLoad(const Settings *s, int languages[2]);

void *findGameSetting(u8 *module, const char *name); // address of the setting's value
