// The background thread: watches the keys, loads newly chosen languages and saves the settings.
#pragma once
#include "common.h"

enum { TOGGLE_KEY = 1, FREEZE_KEY = 2 };
extern volatile LONG g_waitingForKey; // the key the user is choosing on the settings page, 0 = none

void setKey(int which, int key);
DWORD WINAPI backgroundThread(void *unused);
int isKeyHeld(int key); // right now, and the game has the keyboard; from any thread
