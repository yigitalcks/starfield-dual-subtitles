// Reads dialogue tables (*.ilstrings) from the game's .ba2 archives or from loose files.
#pragma once
#include "common.h"
#include "settings.h"

extern wchar_t g_dataDir[MAX_PATH * 2]; // the game's Data folder, with a backslash at the end
// Documents\My Games\Starfield\Data\, which the game reads as well. Empty when it is not known.
extern wchar_t g_documentsDataDir[MAX_PATH * 2];

// The whole table file of a plugin ("Starfield.esm") in a language ("de"), or 0. The caller frees it with
// memFree. Not safe to call from two threads at once: callers hold g_loadLock.
u8 *loadTableFile(const char *plugin, const char *language, u32 *size);

// Adds the languages that the game does not have: "Data\strings\starfield_tr.ilstrings" adds Turkish ("tr").
// Looks into both Data folders.
// Called once, before the settings are read.
void findInstalledTranslations(void);
