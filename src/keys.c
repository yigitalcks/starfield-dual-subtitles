#include "keys.h"
#include "freeze.h"
#include "tables.h"

volatile LONG g_waitingForKey = -1;

#define ROUND_MS 20          // time between two looks at the keys
#define ROUNDS_PER_UPDATE 30 // languages and the settings file follow a change within 600 ms

static int isDown(int key) {
    return (GetAsyncKeyState(key) & 0x8000) != 0;
}

// 1 when the key went down since the last look. The lowest bit also reports a tap that began and ended in
// between.
static int wasTapped(int key, int *wasDown) {
    int state = key ? GetAsyncKeyState(key) : 0;
    int down = (state & 0x8000) != 0;
    int tapped = (down || (state & 1)) && !*wasDown;
    *wasDown = down;
    return tapped;
}

static int gameIsInFront(void) {
    DWORD process = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &process);
    return process == GetCurrentProcessId();
}

int isKeyHeld(int key) {
    return isDown(key) && gameIsInFront();
}

static int pressedKey(void) { // one that can be chosen, or 0
    for (int key = '0'; key <= 'Z'; key++)
        if ((key <= '9' || key >= 'A') && isDown(key))
            return key;
    for (int key = VK_F1; key < VK_F1 + 24; key++)
        if (isDown(key))
            return key;
    for (int key = VK_PRIOR; key <= VK_DOWN; key++) // Page Up, Page Down, End, Home and the arrows
        if (isDown(key))
            return key;
    return 0;
}

void setKey(int which, int key) { // one key cannot do both
    AcquireSRWLockExclusive(&g_lock);
    for (int i = 0; i < KEY_COUNT; i++)
        if (g_settings.keys[i] == key)
            g_settings.keys[i] = 0;
    g_settings.keys[which] = key;
    ReleaseSRWLockExclusive(&g_lock);
    InterlockedExchange(&g_settingsChanged, 1);
}

static void toggleSecondSubtitle(void *task) { // main thread, if there are tasks
    (void)task;
    const char *menu = g_freeze.addTask ? openMenu() : 0;
    if (menu) {
        logIgnoredKey("Second subtitle", menu);
        return;
    }
    AcquireSRWLockExclusive(&g_lock);
    g_settings.enabled = !g_settings.enabled;
    ReleaseSRWLockExclusive(&g_lock);
    InterlockedExchange(&g_settingsChanged, 1);
}

static Task g_toggleTask = NEW_TASK(toggleSecondSubtitle);

static void onToggleKey(void) {
    if (g_freeze.addTask)
        g_freeze.addTask(&g_toggleTask);
    else
        toggleSecondSubtitle(0); // this game version was not recognised: we cannot ask which menus are open
}

DWORD WINAPI backgroundThread(void *unused) {
    (void)unused;
    int toggleWasDown = 1, freezeWasDown = 1; // 1: a key that is held right now does not count
    for (int round = 1;; round++) {
        AcquireSRWLockShared(&g_lock);
        int toggleKey = g_settings.keys[TOGGLE_KEY], freezeKey = g_settings.keys[FREEZE_KEY];
        ReleaseSRWLockShared(&g_lock);

        watchFreeze();
        if (g_waitingForKey >= 0) {
            int key = pressedKey();
            if (gameIsInFront() && (key || isDown(VK_ESCAPE))) {
                if (key)
                    setKey(g_waitingForKey, key);
                InterlockedExchange(&g_waitingForKey, -1);
                toggleWasDown = freezeWasDown = 1;
            }
        } else {
            int toggle = wasTapped(toggleKey, &toggleWasDown), freeze = wasTapped(freezeKey, &freezeWasDown);
            if ((toggle || freeze) && gameIsInFront()) {
                if (toggle)
                    onToggleKey();
                if (freeze)
                    setFrozen(!g_wantFrozen);
            }
        }

        if (round % ROUNDS_PER_UPDATE == 0) {
            loadChosenLanguages();
            if (InterlockedExchange(&g_settingsChanged, 0))
                saveSettings();
        }
        Sleep(ROUND_MS);
    }
}
