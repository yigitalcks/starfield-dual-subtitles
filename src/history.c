#include "history.h"

#define MAX_LINES 200 // the oldest lines make room for new ones
#define MAX_CHOICES 16

typedef struct {
    char *text;   // in its packed form
    int isAnswer; // said by the player
} SaidLine;

typedef struct {
    char *text;
    u32 id;
} Choice;

static SRWLOCK g_historyLock = SRWLOCK_INIT; // guards everything below
static SaidLine g_lines[MAX_LINES];
static int g_lineCount;
static Choice g_choices[MAX_CHOICES]; // what the player could choose lately
static int g_nextChoice;              // the place that is used next; the oldest choice is there
static volatile LONG g_inConversation;

static char *copyText(const char *text) {
    int size = lstrlenA(text) + 1;
    char *copy = memAlloc(size);
    if (copy)
        memcpy(copy, text, size);
    return copy;
}

// ---- for the functions below; the caller holds the lock ----
static void removeLines(int count) { // the oldest ones
    for (int i = 0; i < count; i++)
        memFree(g_lines[i].text);
    for (int i = count; i < g_lineCount; i++)
        g_lines[i - count] = g_lines[i];
    g_lineCount -= count;
}

static void addLine(const char *text, int isAnswer) {
    char *copy = copyText(text);
    if (!copy)
        return;
    if (g_lineCount == MAX_LINES)
        removeLines(1);
    g_lines[g_lineCount++] = (SaidLine){copy, isAnswer};
}

static Choice *findChoice(u32 id) {
    for (int i = 0; i < MAX_CHOICES; i++)
        if (g_choices[i].text && g_choices[i].id == id)
            return &g_choices[i];
    return 0;
}

// ---- called by the hooks ----
void setConversation(int open) {
    if (InterlockedExchange(&g_inConversation, open) == open)
        return;
    AcquireSRWLockExclusive(&g_historyLock);
    removeLines(g_lineCount);
    if (!open) // when it opens, the first choices may already have been sent
        for (int i = 0; i < MAX_CHOICES; i++) {
            memFree(g_choices[i].text);
            g_choices[i].text = 0;
        }
    ReleaseSRWLockExclusive(&g_historyLock);
}

void rememberLine(const char *field, const char *text) {
    if (!g_inConversation || !text || !*text || !field || !sameText(field, "sSubtitleText"))
        return;
    AcquireSRWLockExclusive(&g_historyLock);
    const SaidLine *last = g_lineCount ? &g_lines[g_lineCount - 1] : 0;
    if (!last || last->isAnswer || !sameText(last->text, text)) // the game may send a line twice
        addLine(text, 0);
    ReleaseSRWLockExclusive(&g_historyLock);
}

void rememberChoice(u32 id, const char *text) {
    if (!text || !*text)
        return;
    AcquireSRWLockExclusive(&g_historyLock);
    Choice *choice = findChoice(id); // the numbers may start again with the next question
    if (!choice) {
        choice = &g_choices[g_nextChoice];
        g_nextChoice = (g_nextChoice + 1) % MAX_CHOICES;
    }
    memFree(choice->text);
    *choice = (Choice){copyText(text), id};
    ReleaseSRWLockExclusive(&g_historyLock);
}

void rememberAnswer(u32 id) {
    AcquireSRWLockExclusive(&g_historyLock);
    const Choice *choice = findChoice(id);
    if (choice && g_inConversation)
        addLine(choice->text, 1);
    ReleaseSRWLockExclusive(&g_historyLock);
}

// ---- for the panel ----
int eachRememberedLine(void (*draw)(const char *stored, int isAnswer)) {
    AcquireSRWLockShared(&g_historyLock);
    int count = g_lineCount;
    for (int i = 0; draw && i < count; i++)
        draw(g_lines[i].text, g_lines[i].isAnswer);
    ReleaseSRWLockShared(&g_historyLock);
    return count;
}
