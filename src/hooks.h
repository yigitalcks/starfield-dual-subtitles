// The places in the game's text system where the plugin steps in.
#pragma once
#include "tables.h"

typedef StringTable *(*LoadTableFn)(StringTable *table, const char *plugin, const char *extension,
                                    u8 inMemory);
typedef void (*LookupFn)(StringTable *table, u32 id, void *gameString);
typedef void *(*AssignStringFn)(void *gameString, const char *text);
typedef void (*SendTextFn)(void *value, void *a, void *movie,
                           u64 where); // where: index or name of a text field

typedef struct {
    u8 *loadTable, *lookup, *sendByIndex, *sendByName;
} TextFunctions;

extern AssignStringFn g_assignString; // gives a string of the game a new text

int findTextFunctions(u8 *module, TextFunctions *found); // 0 = this game version is not supported
int installTextHooks(const TextFunctions *functions); // 0 = failed; some hooks may be installed all the same

// The player's answers, for the conversation panel.
typedef u32 *(*ReadAnswerFn)(u32 *id, void *event);
u8 *findReadAnswer(u8 *module); // 0 = not found
int hookReadAnswer(u8 *readAnswer);
