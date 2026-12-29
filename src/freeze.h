// Freezes the game while the subtitles stay on screen.
//
// The game counts the menus that pause it. Its own function for that is called here under the console's name,
// so world, voices, lips, scenes and script timers stop and continue exactly as with the console. One thing
// differs: during such a pause the game's subtitle update removes every line whose speaker is not part of a
// conversation menu. That update is therefore not run while the game is frozen.
#pragma once
#include "hooks.h"
#include "sfse.h"

typedef void (*SubtitleUpdateFn)(void *self);
typedef void (*PauseFn)(void *ui, void *menuName, u64 on);
typedef u8 (*IsMenuOpenFn)(void *ui, void *menuName);

typedef struct {
    u8 **game, **ui;    // the game's variables that point to its main object and its user interface
    u32 pauseCounter;   // where the user interface object counts the menus that pause the game
    u8 *subtitleUpdate; // the function to hook ...
    SubtitleUpdateFn origSubtitleUpdate; // ... and how to run the original
    PauseFn pause;
    IsMenuOpenFn isMenuOpen;
    AddTaskFn addTask; // SFSE's task queue; set last: 0 = freezing is not available
} Freeze;

extern Freeze g_freeze;
extern volatile LONG g_wantFrozen, g_frozen; // what was asked for, and what is the case

int findFreezeFunctions(u8 *module);
int hookSubtitleUpdate(void);
const char *openMenu(void); // main thread only: the open menu in which the keys do nothing, 0 = none
void logIgnoredKey(const char *key, const char *menu);
void setFrozen(int on); // from any thread; happens a moment later on the main thread
void watchFreeze(void); // call regularly: ends the freeze when a menu opens
