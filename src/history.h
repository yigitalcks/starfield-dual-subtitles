// Remembers the lines of the current conversation, so that they can be read again while the game is frozen.
//
// Only conversations with a menu count: their beginning and end are known. Lines are kept in their packed
// form, so they are always shown with the settings of the moment.
#pragma once
#include "common.h"

// Main thread, once per frame: is a conversation open? A new one starts with an empty history.
void setConversation(int open);

// Every text on its way to the screen. "field" is the name of the text field, or 0.
void rememberLine(const char *field, const char *text);

// The answers that the player can choose from, and the one that was chosen. "id" is the game's number for it.
void rememberChoice(u32 id, const char *text);
void rememberAnswer(u32 id);

// Calls "draw" for each line, oldest first, and returns how many there are.
int eachRememberedLine(void (*draw)(const char *stored, int isAnswer));
