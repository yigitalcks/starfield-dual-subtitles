// Builds subtitle lines, in two steps:
//
// 1. storeLine: the game fetches a line once, when it loads the dialogue record, and keeps it. At that
//    moment all texts of the line are packed into one:
//        We got boarders!<br><font color='#5AA9FF' ds='00000014781'>Wir werden geentert!</font>
// 2. renderLine: each time a line is sent to the screen, it is unpacked again and put together with the
//    settings of that moment. That is why a change of settings also reaches lines loaded long ago.
#pragma once
#include "tables.h"

// The packed form of a line, or 0 when there is nothing to add to the game's text. Free it with memFree.
char *storeLine(StringTable *table, u32 id);

// Finds the mark that packed lines contain. 0 = an ordinary text. Runs for every text of the user interface.
const char *findMark(const char *text);

// The text to show for a packed line, or 0. "mark" comes from findMark. Free it with memFree.
// firstOnly: the text field cannot show colours. "spaceInFront" bytes are left free before the text.
char *renderLine(const char *stored, const char *mark, int firstOnly, u32 spaceInFront);

// The same texts without colours, tags or markup, for the conversation panel. "mark" may be 0. Returns how
// many there are (0 to 2); free each with memFree.
int plainTexts(const char *stored, const char *mark, char *texts[2], int languages[2]);

const char *chooseLanguageHint(void); // shown while the second subtitle is on but has no language
