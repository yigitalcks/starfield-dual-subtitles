// The background thread: watches the keys, loads newly chosen languages and saves the settings.
#pragma once
#include "settings.h"

extern volatile LONG g_waitingForKey; // the key the user is choosing on the settings page, -1 = none

void setKey(int which, int key); // which: TOGGLE_KEY, FREEZE_KEY, ...
DWORD WINAPI backgroundThread(void *unused);
int isKeyHeld(int key); // right now, and the game has the keyboard; from any thread
