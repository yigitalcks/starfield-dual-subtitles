#include "archive.h"

wchar_t g_dataDir[MAX_PATH * 2], g_documentsDataDir[MAX_PATH * 2];

// ---- file access ----
static int readAt(HANDLE file, u64 offset, void *to, u32 n) {
    LARGE_INTEGER position;
    position.QuadPart = offset;
    DWORD got;
    return SetFilePointerEx(file, position, 0, FILE_BEGIN) && ReadFile(file, to, n, &got, 0) && got == n;
}

static HANDLE openForReading(const wchar_t *path) {
    return CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, 0,
                       OPEN_EXISTING, 0, 0);
}

static void dataPath(wchar_t *path, const wchar_t *name) {
    lstrcpyW(path, g_dataDir);
    lstrcatW(path, name);
}

// A loose file. The one in Documents wins, as in the game.
static HANDLE openLooseFile(const wchar_t *name) {
    wchar_t path[MAX_PATH * 3];
    HANDLE file = INVALID_HANDLE_VALUE;
    if (g_documentsDataDir[0]) {
        lstrcpyW(path, g_documentsDataDir);
        lstrcatW(path, name);
        file = openForReading(path);
    }
    if (file == INVALID_HANDLE_VALUE) {
        dataPath(path, name);
        file = openForReading(path);
    }
    return file;
}

// Compares file names: capitals do not matter, \ and / are the same. "name" has a length and no 0 at the end.
static int sameName(const char *name, u32 length, const char *wanted) {
    u32 i = 0;
    for (; i < length && wanted[i]; i++) {
        char a = name[i], b = wanted[i];
        if (a == '\\')
            a = '/';
        if (a >= 'A' && a <= 'Z')
            a += 32;
        if (b >= 'A' && b <= 'Z')
            b += 32;
        if (a != b)
            return 0;
    }
    return i == length && !wanted[i];
}

// ---- index of all dialogue tables ----
// A .ba2 archive of the general kind (GNRL) looks like this:
//   header    "BTDX", version (4 bytes), "GNRL", number of files (4), position of the name list (8);
//             versions 2 and 3 add 8 and 12 more bytes
//   records   36 bytes per file; at +16 position (8), at +24 packed size (4, 0 = not packed), at +28 size (4)
//   contents
//   names     per file: length (2 bytes), name; in the same order as the records
#define BA2_HEADER_SIZE 24
#define BA2_RECORD_SIZE 36
// Far above anything the game has. More than this means that the file is damaged.
#define MAX_NAMES_SIZE 0x10000000 // 256 MB
#define MAX_FILES_IN_ARCHIVE 7000000

typedef struct {
    char name[200];
    wchar_t archive[200];
    u64 offset;
    u32 packedSize, size;
} TableFile;

static TableFile *g_files; // every table of every language, in the order the archives were found
static u32 g_fileCount, g_fileCapacity;
static int g_indexBuilt;

static TableFile *newTableFile(void) {
    if (g_fileCount == g_fileCapacity) {
        u32 capacity = g_fileCapacity ? g_fileCapacity * 2 : 64;
        TableFile *bigger = memAlloc(capacity * sizeof(TableFile));
        if (!bigger)
            return 0;
        if (g_files)
            memcpy(bigger, g_files, g_fileCount * sizeof(TableFile));
        memFree(g_files);
        g_files = bigger;
        g_fileCapacity = capacity;
    }
    TableFile *file = &g_files[g_fileCount++];
    memset(file, 0, sizeof *file);
    return file;
}

NOINLINE static void indexArchive(const wchar_t *archive, const char *suffix) {
    wchar_t path[MAX_PATH * 3];
    dataPath(path, archive);
    HANDLE file = openForReading(path);
    if (file == INVALID_HANDLE_VALUE)
        return;
    u8 header[BA2_HEADER_SIZE], *names = 0, *records = 0;
    LARGE_INTEGER fileSize;
    if (!readAt(file, 0, header, BA2_HEADER_SIZE) || memcmp(header, "BTDX", 4) ||
        memcmp(header + 8, "GNRL", 4) || !GetFileSizeEx(file, &fileSize))
        goto end;
    u32 version = *(u32 *)(header + 4), count = *(u32 *)(header + 12);
    u64 namesAt = *(u64 *)(header + 16);
    u32 recordsAt = version == 2 ? 32 : version == 3 ? 36 : 24;
    if (!namesAt || namesAt >= (u64)fileSize.QuadPart || (u64)fileSize.QuadPart - namesAt > MAX_NAMES_SIZE ||
        count > MAX_FILES_IN_ARCHIVE)
        goto end;

    u32 namesSize = (u32)(fileSize.QuadPart - namesAt), suffixLength = lstrlenA(suffix);
    names = memAlloc(namesSize);
    if (!names || !readAt(file, namesAt, names, namesSize))
        goto end;
    u32 at = 0;
    for (u32 i = 0; i < count && at + 2 <= namesSize; i++) {
        u32 length = *(u16 *)(names + at);
        at += 2;
        if (at + length > namesSize)
            break;
        const char *name = (char *)names + at;
        at += length;
        if (length <= suffixLength || length >= 200 ||
            !sameName(name + length - suffixLength, suffixLength, suffix))
            continue;
        if (!records) { // only read for archives that contain a table
            records = memAlloc((size_t)count * BA2_RECORD_SIZE);
            if (!records || !readAt(file, recordsAt, records, count * BA2_RECORD_SIZE))
                goto end;
        }
        TableFile *found = newTableFile();
        if (!found)
            goto end;
        const u8 *record = records + (size_t)i * BA2_RECORD_SIZE;
        memcpy(found->name, name, length);
        lstrcpynW(found->archive, archive, 200);
        found->offset = *(u64 *)(record + 16);
        found->packedSize = *(u32 *)(record + 24);
        found->size = *(u32 *)(record + 28);
    }
end:
    memFree(names);
    memFree(records);
    CloseHandle(file);
}

NOINLINE static void buildIndex(void) {
    wchar_t pattern[MAX_PATH * 3];
    dataPath(pattern, L"*.ba2");
    WIN32_FIND_DATAW found;
    HANDLE search = FindFirstFileW(pattern, &found);
    if (search != INVALID_HANDLE_VALUE) {
        do
            indexArchive(found.cFileName, ".ilstrings");
        while (FindNextFileW(search, &found));
        FindClose(search);
    }
    logLine("Found %u dialogue tables in the game archives (all languages)", g_fileCount);
}

// ---- loading one table ----
#define MAX_TABLE_SIZE 0x20000000 // 512 MB

NOINLINE u8 *loadTableFile(const char *plugin, const char *language, u32 *size) {
    char base[160], name[220];
    lstrcpynA(base, plugin, 160);
    for (int i = lstrlenA(base); i--;)
        if (base[i] == '.') { // like the game: cut at the last dot
            base[i] = 0;
            break;
        }
    wsprintfA(name, "strings/%s_%s.ilstrings", base, language);

    // A loose file wins over the archives.
    wchar_t wideName[220], path[MAX_PATH * 3];
    MultiByteToWideChar(CP_ACP, 0, name, -1, wideName, 220);
    HANDLE file = openLooseFile(wideName);
    u64 offset = 0;
    u32 n = 0;
    if (file != INVALID_HANDLE_VALUE) {
        LARGE_INTEGER fileSize;
        if (GetFileSizeEx(file, &fileSize) && fileSize.QuadPart < MAX_TABLE_SIZE)
            n = (u32)fileSize.QuadPart;
    } else {
        if (!g_indexBuilt) {
            buildIndex();
            g_indexBuilt = 1;
        }
        for (u32 i = g_fileCount; i-- && file == INVALID_HANDLE_VALUE;) {
            TableFile *found = &g_files[i];
            if (!sameName(found->name, lstrlenA(found->name), name))
                continue;
            if (found->packedSize) {
                logLine("%s: compressed archive entry, skipped", name);
                continue;
            }
            dataPath(path, found->archive);
            file = openForReading(path);
            offset = found->offset;
            n = found->size;
        }
    }
    if (file == INVALID_HANDLE_VALUE)
        return 0;

    u8 *data = n >= 8 && n < MAX_TABLE_SIZE ? memAlloc(n) : 0;
    if (data && !readAt(file, offset, data, n)) {
        memFree(data);
        data = 0;
    }
    CloseHandle(file);
    *size = n;
    return data;
}

// ---- translations made by players ----
#define TRANSLATION_START "starfield_"
#define TRANSLATION_END ".ilstrings"

NOINLINE static void findTranslationsIn(const wchar_t *dataDir) {
    wchar_t pattern[MAX_PATH * 3];
    lstrcpyW(pattern, dataDir);
    lstrcatW(pattern, L"strings\\starfield_*.ilstrings");
    WIN32_FIND_DATAW found;
    HANDLE search = FindFirstFileW(pattern, &found);
    if (search == INVALID_HANDLE_VALUE)
        return;
    do {
        // Only plain letters and digits make a language code, so anything else may become '?'.
        char name[MAX_PATH];
        int i = 0;
        for (; found.cFileName[i] && i < MAX_PATH - 1; i++)
            name[i] = found.cFileName[i] < 128 ? (char)found.cFileName[i] : '?';
        name[i] = 0;
        int start = sizeof TRANSLATION_START - 1, end = i - (int)(sizeof TRANSLATION_END - 1);
        if (end <= start)
            continue;
        name[end] = 0;
        if (addLanguage(name + start))
            logLine("Found a translation: %s (%s)", g_languages[g_languageCount - 1].name,
                    g_languages[g_languageCount - 1].code);
    } while (FindNextFileW(search, &found));
    FindClose(search);
}

void findInstalledTranslations(void) {
    if (g_documentsDataDir[0])
        findTranslationsIn(g_documentsDataDir);
    findTranslationsIn(g_dataDir);
}
