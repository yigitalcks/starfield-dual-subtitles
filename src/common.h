// Things every other file uses: short type names, memory, the log file.
#pragma once
#include <windows.h>

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long long u64;

#define COUNT(array) (sizeof(array) / sizeof((array)[0]))
#define NOINLINE __attribute__((noinline)) // keeps big local buffers off the stack of the calling function

int sameText(const char *a, const char *b); // exactly the same; lstrcmpA follows language rules and is slow

void *memAlloc(size_t size); // 0 when there is no memory left
void memFree(void *p);       // 0 is allowed

extern wchar_t g_logPath[MAX_PATH * 2]; // empty: nothing is logged
void logLine(const char *format, ...);  // format as in wsprintfA, which has no %f
