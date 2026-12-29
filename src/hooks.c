#include "hooks.h"
#include "lines.h"
#include "memory.h"

AssignStringFn g_assignString;
static LoadTableFn g_origLoadTable; // these four run the game's original functions
static LookupFn g_origLookup;
static SendTextFn g_origSendByIndex, g_origSendByName;

// ---- our versions of the game's functions ----
// The game creates a string table: load the other languages too.
static StringTable *onLoadTable(StringTable *table, const char *plugin, const char *extension, u8 inMemory) {
    int isDialogue = extension && !lstrcmpiA(extension, ".ILSTRINGS");
    if (isDialogue)
        inMemory = 1; // otherwise the game may read single lines from the file
    StringTable *result = g_origLoadTable(table, plugin, extension, inMemory);
    if (isDialogue && result && plugin)
        addTable(result, plugin);
    return result;
}

// The game fetches a line from a table: give it all languages at once.
static void onLookup(StringTable *table, u32 id, void *gameString) {
    g_origLookup(table, id, gameString);
    char *packed = id ? storeLine(table, id) : 0;
    if (packed) {
        g_assignString(gameString, packed);
        memFree(packed);
    }
}

// A text on its way to the user interface is {vtable, parent, changed, game string}, 8 bytes each.
// A game string has a header of 0x18 bytes with a pointer at +8 and flags at +0x14; the text follows.
// Flag 2 means "the text is in the string that the pointer leads to". SIG_SEND checks all of these offsets.
#define STRING_HEADER 0x18
static const char *textOfGameString(const u8 *string) {
    while (string && (*(u32 *)(string + 0x14) & 2))
        string = *(u8 **)(string + 8);
    return string ? (const char *)string + STRING_HEADER : 0;
}

// The game sends a text to the user interface: unpack it if it is one of ours. This runs for every text there
// is, so an ordinary one is only searched for the mark and passed on.
static void sendText(SendTextFn original, void *value, void *a, void *movie, u64 where, const char *field) {
    const char *text = textOfGameString(*(u8 **)((u8 *)value + 0x18));
    const char *mark = text ? findMark(text) : 0;
    char *string = 0;
    if (mark) {
        int firstOnly = field && !lstrcmpA(field, "sResponseText"); // Precognition preview: no colours
        string = renderLine(text, mark, firstOnly, STRING_HEADER);
    }
    if (!string) {
        original(value, a, movie, where);
        return;
    }
    static volatile LONG logged;
    if (!InterlockedExchange(&logged, 1))
        logLine("First dual line sent to the screen");

    memset(string, 0, STRING_HEADER); // a game string of our own ...
    u64 copy[4];                      // ... in a copy of the value
    memcpy(copy, value, sizeof copy);
    copy[3] = (u64)string;
    original(copy, a, movie, where); // copies the text before it returns
    memFree(string);
}

static void onSendByIndex(void *value, void *a, void *movie, u64 index) {
    sendText(g_origSendByIndex, value, a, movie, index, 0);
}

static void onSendByName(void *value, void *a, void *movie, u64 name) {
    sendText(g_origSendByName, value, a, movie, name, (const char *)name);
}

// ---- finding them ----
// The offsets in the comments are those of game version 1.16.244 (address in the exe minus 0x140000000).

// clang-format off
// 0x647820: creates a string table (this, plugin, extension, in memory)
static const u16 SIG_LOAD_TABLE[] = {0x48, 0x89, 0x5c, 0x24, 0x10, 0x44, 0x88, 0x4c, 0x24, 0x20, 0x48, 0x89, 0x4c, 0x24, 0x08, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x8d, 0xac, 0x24, ANY, ANY, ANY, ANY, 0x48, 0x81, 0xec, ANY, ANY, ANY, ANY};
// inside it: stores the texts at +0x10, where StringTable.texts is
static const u16 SIG_STORE_TEXTS[] = {0x49, 0x89, 0x5c, 0x24, 0x10, 0xeb, 0x08, 0x48, 0x8b, 0xcb, 0xe8, ANY, ANY, ANY, ANY};
// 0x6491d0: fetches one line (this, id, result)
static const u16 SIG_LOOKUP[] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x89, 0x54, 0x24, 0x10, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x8b, 0xec, 0x48, 0x83, 0xec, ANY, 0x49, 0x8b, 0xf0, 0x8b, 0xda, 0x4c, 0x8b, 0xf9};
// inside it: if (length > 1) assign(result, text + 4). The call at +12 leads to the function that sets a string.
static const u16 SIG_CALL_ASSIGN[] = {0x83, 0x3a, 0x01, 0x76, ANY, 0x48, 0x83, 0xc2, 0x04, 0x48, 0x8b, 0xce, 0xe8, ANY, ANY, ANY, ANY};
// 0x38c130 and 0x38c180: send a text to a text field, given by index or by name. They differ in one byte.
#define SIG_SEND(byte) {0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x20, 0x48, 0x8b, 0x51, 0x18, byte, 0x8b, 0xd9, 0x49, 0x8b, 0xf8, 0x48, 0x85, 0xd2, 0x74, ANY, 0x8b, 0x42, 0x14, 0xd1, 0xe8, 0xa8, 0x01, 0x74, ANY, 0x48, 0x8b, 0x4a, 0x08, 0xe8, ANY, ANY, ANY, ANY, 0xeb, ANY, 0x48, 0x8d, 0x42, 0x18}
static const u16 SIG_SEND_BY_INDEX[] = SIG_SEND(0x41), SIG_SEND_BY_NAME[] = SIG_SEND(0x49);
// clang-format on

int findTextFunctions(u8 *module, TextFunctions *found) {
    u8 *code;
    size_t size;
    if (!findSection(module, ".text", &code, &size))
        return 0;
    found->loadTable = FIND(code, size, SIG_LOAD_TABLE);
    found->lookup = FIND(code, size, SIG_LOOKUP);
    if (!found->loadTable || !found->lookup)
        return 0;
    u8 *callAssign = FIND(found->lookup, 0x360, SIG_CALL_ASSIGN);
    if (!callAssign || !FIND(found->loadTable, 0x460, SIG_STORE_TEXTS))
        return 0;
    g_assignString = (AssignStringFn)callTarget(callAssign + 12);
    found->sendByIndex = FIND(code, size, SIG_SEND_BY_INDEX);
    found->sendByName = FIND(code, size, SIG_SEND_BY_NAME);
    return found->sendByIndex && found->sendByName;
}

int installTextHooks(const TextFunctions *functions) {
    // The display hooks come first: without them no packed line may be stored. If a later one fails, those
    // that are already installed do no harm: they find nothing to unpack. The lengths are those of the whole
    // instructions at the start of each signature.
    g_origSendByIndex = (SendTextFn)hookFunction(functions->sendByIndex, 14, onSendByIndex);
    if (!g_origSendByIndex)
        return 0;
    g_origSendByName = (SendTextFn)hookFunction(functions->sendByName, 14, onSendByName);
    if (!g_origSendByName)
        return 0;
    g_origLookup = (LookupFn)hookFunction(functions->lookup, 14, onLookup);
    if (!g_origLookup)
        return 0;
    g_origLoadTable = (LoadTableFn)hookFunction(functions->loadTable, 15, onLoadTable);
    return g_origLoadTable != 0;
}
