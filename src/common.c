#include "common.h"
#include <stdarg.h>

// ---- what the C library would normally provide ----
// The plugin is linked without a C library. The compiler still expects these to exist.
#pragma function(memcpy, memset, memcmp)

void *memcpy(void *to, const void *from, size_t n) {
    void *start = to;
    __asm__ volatile("rep movsb" : "+D"(to), "+S"(from), "+c"(n)::"memory");
    return start;
}

void *memset(void *to, int value, size_t n) {
    void *start = to;
    __asm__ volatile("rep stosb" : "+D"(to), "+c"(n) : "a"(value) : "memory");
    return start;
}

int memcmp(const void *a, const void *b, size_t n) {
    const u8 *x = a, *y = b;
    for (; n; n--, x++, y++) {
        if (*x != *y)
            return *x - *y;
        __asm__ volatile(""); // stops the compiler from turning this loop into a call to memcmp
    }
    return 0;
}

int _fltused = 0; // the linker asks for this when floating point numbers are used

int sameText(const char *a, const char *b) {
    while (*a && *a == *b)
        a++, b++;
    return *a == *b;
}

// ---- memory ----
void *memAlloc(size_t size) {
    return HeapAlloc(GetProcessHeap(), 0, size ? size : 1);
}

void memFree(void *p) {
    if (p)
        HeapFree(GetProcessHeap(), 0, p);
}

// ---- log ----
wchar_t g_logPath[MAX_PATH * 2];

NOINLINE void logLine(const char *format, ...) {
    char line[1100]; // wvsprintfA writes at most 1024 characters
    va_list args;
    va_start(args, format);
    int n = wvsprintfA(line, format, args);
    va_end(args);
    if (!g_logPath[0])
        return;
    line[n++] = '\r';
    line[n++] = '\n';
    HANDLE file =
        CreateFileW(g_logPath, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_ALWAYS, 0, 0);
    if (file == INVALID_HANDLE_VALUE)
        return;
    DWORD written;
    WriteFile(file, line, n, &written, 0);
    CloseHandle(file);
}
