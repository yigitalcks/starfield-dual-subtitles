#include "tables.h"
#include "archive.h"

Table g_tables[MAX_TABLES];
u32 g_tableCount;
int g_loadedLanguages[2] = {NOTHING_LOADED_YET, NOTHING_LOADED_YET};
SRWLOCK g_loadLock = SRWLOCK_INIT;

// ---- looking things up ----
int findTable(const StringTable *game, u32 *index) {
    for (*index = 0; *index < g_tableCount; ++*index)
        if (g_tables[*index].game == game)
            return 1;
    return 0;
}

const Entry *findEntry(const Entry *entries, u32 count, u32 id) { // binary search
    u32 low = 0, high = count;
    while (low < high) {
        u32 middle = low + (high - low) / 2;
        if (entries[middle].id < id)
            low = middle + 1;
        else
            high = middle;
    }
    return low < count && entries[low].id == id ? &entries[low] : 0;
}

u32 withoutTrailingZeros(const u8 *text, u32 length) {
    while (length && !text[length - 1])
        length--;
    return length;
}

#define FILE_HEADER 8
static Entry *entriesOf(const Translation *t) {
    return (Entry *)(t->file + FILE_HEADER);
}

const u8 *translatedText(const Translation *t, u32 id, u32 *length) {
    const Entry *entry = t->file ? findEntry(entriesOf(t), t->count, id) : 0;
    if (!entry || (u64)entry->offset + 4 > t->textsSize)
        return 0;
    const u8 *text = t->file + FILE_HEADER + (size_t)t->count * sizeof(Entry) + entry->offset;
    u32 stored = *(u32 *)text;
    text += 4;
    if ((u64)entry->offset + 4 + stored > t->textsSize || stored > MAX_TEXT)
        return 0;
    *length = withoutTrailingZeros(text, stored);
    return text;
}

// ---- loading ----
static void sortEntries(Entry *entries, u32 count, Entry *temporary) { // merge sort
    for (u32 width = 1; width < count; width *= 2) {
        for (u32 start = 0; start < count; start += 2 * width) {
            u32 a = start, aEnd = min(start + width, count);
            u32 b = aEnd, bEnd = min(start + 2 * width, count), to = start;
            while (a < aEnd || b < bEnd) {
                int takeA = b >= bEnd || (a < aEnd && entries[a].id <= entries[b].id);
                temporary[to++] = takeA ? entries[a++] : entries[b++];
            }
        }
        memcpy(entries, temporary, (size_t)count * sizeof(Entry));
    }
}

static void freeTranslation(Translation *t) {
    memFree(t->file);
    memset(t, 0, sizeof *t);
}

static Translation loadTranslation(const char *plugin, int language) { // caller holds g_loadLock
    Translation t;
    memset(&t, 0, sizeof t);
    t.language = language;
    if (language < 0)
        return t;
    u32 size = 0;
    t.file = loadTableFile(plugin, g_languages[language].code, &size);
    if (!t.file)
        return t;
    t.count = *(u32 *)t.file;
    u64 textsStart = FILE_HEADER + (u64)t.count * sizeof(Entry);
    if (textsStart > size || !t.count) {
        if (t.count)
            logLine("%s: damaged table", plugin);
        freeTranslation(&t);
        return t;
    }
    t.textsSize = (u32)(size - textsStart);

    Entry *entries = entriesOf(&t);
    for (u32 i = 1; i < t.count; i++)
        if (entries[i].id < entries[i - 1].id) { // not sorted; the official tables always are
            Entry *temporary = memAlloc((size_t)t.count * sizeof(Entry));
            if (!temporary) {
                freeTranslation(&t);
                return t;
            }
            sortEntries(entries, t.count, temporary);
            memFree(temporary);
            break;
        }
    return t;
}

#define ENOUGH 0x40000000                   // 1 GB: no table is larger, so there is no need to look further
static u64 readableBytes(const u8 *start) { // how far one can read from here without a crash
    const u8 *p = start;
    MEMORY_BASIC_INFORMATION info;
    while ((u64)(p - start) < ENOUGH && VirtualQuery(p, &info, sizeof info) && info.State == MEM_COMMIT &&
           !(info.Protect & (PAGE_NOACCESS | PAGE_GUARD)))
        p = (u8 *)info.BaseAddress + info.RegionSize;
    return p - start;
}

// In both functions below, files are read before g_lock is taken, so that the game never waits for the disk.
NOINLINE void addTable(StringTable *game, const char *plugin) {
    if (!game->count || !game->entries || !game->texts)
        return;
    AcquireSRWLockExclusive(&g_loadLock);
    findGameLanguage();
    if (g_loadedLanguages[0] == NOTHING_LOADED_YET)
        languagesToLoad(&g_settings, g_loadedLanguages);
    Translation loaded[2], old[2];
    for (int i = 0; i < 2; i++)
        loaded[i] = loadTranslation(plugin, g_loadedLanguages[i]);
    u64 readable = readableBytes(game->texts);

    AcquireSRWLockExclusive(&g_lock);
    u32 index;
    int known = findTable(game, &index), hasRoom = index < MAX_TABLES;
    if (hasRoom) {
        Table *table = &g_tables[index];
        if (known)
            memcpy(old, table->translations, sizeof old);
        else {
            g_tableCount++;
            memset(old, 0, sizeof old);
        }
        table->game = game;
        table->readable = readable;
        memcpy(table->translations, loaded, sizeof loaded);
        lstrcpynA(table->plugin, plugin, 160);
    } else
        memcpy(old, loaded, sizeof old); // not used after all
    ReleaseSRWLockExclusive(&g_lock);

    if (hasRoom)
        for (int i = 0; i < 2; i++)
            if (g_loadedLanguages[i] >= 0)
                logLine("%s: %u lines, %u in %s", plugin, game->count, loaded[i].count,
                        g_languages[g_loadedLanguages[i]].name);
    freeTranslation(&old[0]);
    freeTranslation(&old[1]);
    ReleaseSRWLockExclusive(&g_loadLock);
}

void loadChosenLanguages(void) {
    AcquireSRWLockExclusive(&g_loadLock);
    AcquireSRWLockShared(&g_lock);
    Settings settings = g_settings;
    u32 count = g_tableCount;
    ReleaseSRWLockShared(&g_lock);
    if (g_loadedLanguages[0] != NOTHING_LOADED_YET) {
        int wanted[2];
        languagesToLoad(&settings, wanted);
        if (wanted[0] == g_loadedLanguages[1] || wanted[1] == g_loadedLanguages[0]) {
            int other = wanted[0]; // keep what is already loaded in its place
            wanted[0] = wanted[1];
            wanted[1] = other;
        }
        for (int place = 0; place < 2; place++) {
            if (wanted[place] == g_loadedLanguages[place])
                continue;
            g_loadedLanguages[place] = wanted[place];
            for (u32 i = 0; i < count; i++) {
                Translation loaded = loadTranslation(g_tables[i].plugin, wanted[place]), old;
                AcquireSRWLockExclusive(&g_lock);
                old = g_tables[i].translations[place];
                g_tables[i].translations[place] = loaded;
                ReleaseSRWLockExclusive(&g_lock);
                freeTranslation(&old);
            }
            if (wanted[place] >= 0)
                logLine("Loaded %s", g_languages[wanted[place]].name);
        }
    }
    ReleaseSRWLockExclusive(&g_loadLock);
}
