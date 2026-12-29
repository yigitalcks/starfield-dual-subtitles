// The dialogue tables the game has loaded, each with the same table in up to two other languages.
#pragma once
#include "languages.h"

// The start of a table file: count (4 bytes), size of the texts (4), entries, texts.
// A text is its length (4 bytes) followed by its characters.
typedef struct {
    u32 id, offset; // offset: from the start of the texts
} Entry;

typedef struct { // the game's own object
    u32 count, padding;
    Entry *entries; // sorted by id
    u8 *texts;
    u32 textsStart, padding2;
    void *stream;
} StringTable;

typedef struct {
    u8 *file; // 0 = not available
    u32 count, textsSize;
    int language;
} Translation;

typedef struct {
    StringTable *game;
    char plugin[160];
    u64 readable; // bytes that can safely be read from game->texts onwards
    Translation translations[2];
} Table;

#define MAX_TABLES 256
extern Table g_tables[MAX_TABLES]; // guarded by g_lock
extern u32 g_tableCount;

#define NOTHING_LOADED_YET -2
extern int g_loadedLanguages[2]; // languages of the translations, guarded by g_loadLock
extern SRWLOCK g_loadLock;       // held while files are read; always taken before g_lock

void addTable(StringTable *game, const char *plugin); // the game has just loaded this table
void loadChosenLanguages(void);                       // replaces translations after the settings changed

// Callers hold g_lock and keep it for as long as they use the result.
int findTable(const StringTable *game, u32 *index);
const Entry *findEntry(const Entry *entries, u32 count, u32 id);
const u8 *translatedText(const Translation *t, u32 id, u32 *length);
u32 withoutTrailingZeros(const u8 *text, u32 length);
#define MAX_TEXT 0x100000 // a longer text means that the table is damaged
