#include "freeze.h"
#include "history.h"
#include "memory.h"

Freeze g_freeze;
volatile LONG g_wantFrozen, g_frozen;

// ---- finding the game's functions ----
// The offsets in the comments are those of game version 1.16.244 (address in the exe minus 0x140000000).

// clang-format off
// 0x2544a40: a menu starts or stops pausing the game (user interface, name of the menu, on)
static const u16 SIG_PAUSE[] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x48, 0x89, 0x7c, 0x24, 0x18, 0x41, 0x56, 0x48, 0x81, 0xec, 0x80, 0, 0, 0, 0x4c, 0x8b, 0xf2, 0x48, 0x8b, 0xf9, 0x8b, 0xb1, ANY, ANY, 0, 0, 0x8d, 0x46, 0xff, 0x44, 0x8d, 0x4e, 0x01, 0x45, 0x84, 0xc0, 0x44, 0x0f, 0x44, 0xc8, 0x44, 0x89, 0x89, ANY, ANY, 0, 0};
// 0x1ee03e0: updates the subtitles, once per frame
static const u16 SIG_SUBTITLE_UPDATE[] = {0x40, 0x55, 0x53, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x8b, 0xec, 0x48, 0x83, 0xec, 0x78, 0x4c, 0x8b, 0xf9, 0x65, 0x48, 0x8b, 0x04, 0x25, 0x58, 0, 0, 0, 0x4c, 0x8b, 0x28, 0x41, 0xbe, 0xbc, 0, 0, 0, 0x43, 0x0f, 0xb6, 0x0c, 0x2e};
// inside it: asks the main object whether a menu pauses the game (the byte at MENU_PAUSED)
static const u16 SIG_READ_MENU_PAUSED[] = {0x48, 0x8b, 0x05, ANY, ANY, ANY, ANY, 0x80, 0xb8, 0x48, 0x04, 0, 0, 0};
// reads the counter through the pointer to the user interface
static const u16 SIG_READ_COUNTER[] = {0x48, 0x8b, 0x05, ANY, ANY, ANY, ANY, 0x48, 0x8b, 0xfa, 0x83, 0xb8, ANY, ANY, 0, 0, 0, 0x77};
// 0x2544ec0: is this menu open? (user interface, name of the menu)
static const u16 SIG_IS_MENU_OPEN[] = {0x4c, 0x8b, 0xdc, 0x49, 0x89, 0x5b, 0x08, 0x49, 0x89, 0x73, 0x10, 0x57, 0x41, 0x56, 0x41, 0x57, 0x48, 0x83, 0xec, 0x40, 0x48, 0x8b, 0xfa, 0x4c, 0x8b, 0xf9, 0xc5, 0xf9, 0xef, 0xc0, 0xc5, 0xf8, 0x11, 0x44, 0x24, 0x20, 0x45, 0x33, 0xf6, 0x4d, 0x89, 0x73, 0xc8, 0x4d, 0x89, 0x73, 0xd0, 0x48, 0x8d, 0x05, ANY, ANY, ANY, ANY, 0x49, 0x89, 0x43, 0xd8, 0x49, 0x8d, 0x43, 0xc8, 0x49, 0x89, 0x43, 0xe0, 0xbb, 0xff, 0xff, 0xff, 0xff};
// clang-format on

#define MENU_PAUSED 0x448 // in the main object; set from the counter at the start of each frame

int findFreezeFunctions(u8 *module) {
    u8 *code;
    size_t size;
    if (!findSection(module, ".text", &code, &size))
        return 0;
    u8 *pause = FIND(code, size, SIG_PAUSE), *readCounter = FIND(code, size, SIG_READ_COUNTER);
    u8 *isMenuOpen = FIND(code, size, SIG_IS_MENU_OPEN), *update = FIND(code, size, SIG_SUBTITLE_UPDATE);
    if (!pause || !readCounter || !isMenuOpen || !update)
        return 0;
    u8 *readMenuPaused = FIND(update, 0x100, SIG_READ_MENU_PAUSED);
    if (!readMenuPaused)
        return 0;
    // The position of the counter occurs three times. If they differ, we have found the wrong functions.
    u32 counter = *(u32 *)(readCounter + 12);
    if (*(u32 *)(pause + 32) != counter || *(u32 *)(pause + 53) != counter)
        return 0;

    g_freeze.game = variableOfMov(readMenuPaused);
    g_freeze.ui = variableOfMov(readCounter);
    g_freeze.pauseCounter = counter;
    g_freeze.pause = (PauseFn)pause;
    g_freeze.isMenuOpen = (IsMenuOpenFn)isMenuOpen;
    g_freeze.subtitleUpdate = update;
    return 1;
}

static LONG pausingMenus(void) {
    u8 *ui = *g_freeze.ui;
    return ui ? *(volatile LONG *)(ui + g_freeze.pauseCounter) : 0;
}

// ---- menus ----
// The keys do nothing while one of these is open, except for the conversations at the end. The scanner and
// the ship's cockpit are missing: subtitles are shown there. Most of these menus also pause the game.
static const char *const MENUS[] = {
    "Console",       "MainMenu",       "LoadingMenu",     "PauseMenu",         "TextInputMenu",
    "ChargenMenu",   "DataMenu",       "InventoryMenu",   "SkillsMenu",        "PowersMenu",
    "StatusMenu",    "AlmanacMenu",    "BSMissionMenu",   "GalaxyStarMapMenu", "ContainerMenu",
    "BarterMenu",    "PickpocketMenu", "MessageBoxMenu",  "ResearchMenu",      "SpaceshipEditorMenu",
    "PhotoModeMenu", "DialogueMenu",   "ShipDialogueMenu"};
#define CONSOLE 0                        // position in the list
#define CONVERSATIONS (COUNT(MENUS) - 2) // the last two are the conversations: there the keys do work

static void *gameName(int menu) { // main thread: the name as a string of the game
    static u64 names[COUNT(MENUS)];
    if (!names[menu])
        g_assignString(&names[menu], MENUS[menu]);
    return &names[menu];
}

const char *openMenu(void) {
    u8 *ui = *g_freeze.ui;
    if (!ui)
        return 0;
    for (int i = 0; i < (int)CONVERSATIONS; i++)
        if (g_freeze.isMenuOpen(ui, gameName(i)))
            return MENUS[i];
    return !g_frozen && pausingMenus() > 0 ? "a menu that pauses the game" : 0;
}

static int inConversation(void) { // main thread
    u8 *ui = *g_freeze.ui;
    for (int i = CONVERSATIONS; ui && i < (int)COUNT(MENUS); i++)
        if (g_freeze.isMenuOpen(ui, gameName(i)))
            return 1;
    return 0;
}

void logIgnoredKey(const char *key, const char *menu) {
    static int logged;
    if (logged++ < 40)
        logLine("%s key ignored: %s is open", key, menu);
}

// ---- holding the subtitles ----
static void onSubtitleUpdate(void *self) { // main thread
    static int holding;
    if (g_frozen) {
        holding = 1;
        return;
    }
    if (holding) { // just continued: the byte stays set until the next frame begins
        u8 *game = *g_freeze.game;
        if (game && game[MENU_PAUSED] && pausingMenus() <= 0)
            return;
        holding = 0;
    }
    setConversation(inConversation());
    g_freeze.origSubtitleUpdate(self);
}

int hookSubtitleUpdate(void) {
    g_freeze.origSubtitleUpdate =
        (SubtitleUpdateFn)hookFunction(g_freeze.subtitleUpdate, 16, onSubtitleUpdate);
    return g_freeze.origSubtitleUpdate != 0;
}

// ---- freezing and continuing ----
static void applyFreeze(void *task) { // main thread: makes g_frozen what g_wantFrozen says
    (void)task;
    LONG want = g_wantFrozen;
    u8 *ui = *g_freeze.ui;
    if (want == g_frozen)
        return;
    if (!ui) {
        InterlockedExchange(&g_wantFrozen, g_frozen);
        return;
    }
    if (want) {
        const char *menu = openMenu();
        if (menu) {
            logIgnoredKey("Freeze", menu);
            InterlockedCompareExchange(&g_wantFrozen, 0, 1);
            return;
        }
        g_freeze.pause(ui, gameName(CONSOLE), 1);
        InterlockedExchange(&g_frozen, 1);
    } else {
        if (pausingMenus() > 0)
            g_freeze.pause(ui, gameName(CONSOLE), 0);
        InterlockedExchange(&g_frozen, 0);
    }
}

void nothingToDestroy(void *task) {
    (void)task;
}

static Task g_task = NEW_TASK(applyFreeze);

void setFrozen(int on) {
    if (!g_freeze.addTask)
        return;
    InterlockedExchange(&g_wantFrozen, on);
    g_freeze.addTask(&g_task);
}

void watchFreeze(void) { // 1 = only our own pause. More: a menu opened. 0: the game itself ended the pause.
    if (g_frozen && g_wantFrozen && pausingMenus() != 1)
        setFrozen(0);
}
