#include "lines.h"
#include "menu.h"

static u8 *append(u8 *to, const void *bytes, u32 length) {
    memcpy(to, bytes, length);
    return to + length;
}

static u8 *appendText(u8 *to, const char *text) {
    return append(to, text, lstrlenA(text));
}

// ---- the packed form ----
// The game's text, then for each other language: MARK, header, text, "</font>". The header is
//     table (2 hex digits), id of the line (8 hex digits), language (1 digit: 0-9, a-z), "'>"
// While no other language is in use there is one such part without text, so that a language that is chosen
// later can still be looked up. The user interface ignores the unknown attribute "ds", so even a packed line
// that reaches the screen without passing renderLine stays readable.
#define MARK "<br><font color='#5AA9FF' ds='"
#define MARK_LENGTH 30
#define HEADER_LENGTH 13

static char languageDigit(int language) {
    return (char)(language < 10 ? '0' + language : 'a' + language - 10);
}

static int languageFromDigit(char digit) { // -1 = no such language
    int language = digit >= '0' && digit <= '9'   ? digit - '0'
                   : digit >= 'a' && digit <= 'z' ? digit - 'a' + 10
                                                  : -1;
    return language < g_languageCount ? language : -1;
}

static u8 *appendPart(u8 *to, u32 table, u32 id, int language, const u8 *text, u32 length) {
    char header[24];
    wsprintfA(header, "%02x%08x%c'>", table, id, languageDigit(language));
    to = appendText(to, MARK);
    to = appendText(to, header);
    to = append(to, text, length);
    return appendText(to, "</font>");
}

const char *findMark(const char *text) {
    for (; *text; text++) {
        if (*text != '<' || text[1] != 'b')
            continue;
        int i = 2;
        while (i < MARK_LENGTH && text[i] == MARK[i])
            i++;
        if (i == MARK_LENGTH)
            return text;
    }
    return 0;
}

NOINLINE char *storeLine(StringTable *game, u32 id) {
    u8 *packed = 0;
    AcquireSRWLockShared(&g_lock);
    u32 index;
    if (!findTable(game, &index) || !game->texts)
        goto end;
    const Table *table = &g_tables[index];

    // the game's own text
    const Entry *entry = findEntry(game->entries, game->count, id);
    if (!entry || (u64)entry->offset + 4 > table->readable)
        goto end;
    const u8 *text = game->texts + entry->offset;
    u32 length = *(u32 *)text;
    if ((u64)entry->offset + 4 + length > table->readable || length > MAX_TEXT)
        goto end;
    text += 4;
    length = withoutTrailingZeros(text, length);
    if (!length)
        goto end;

    // the other languages
    const Translation *translations = table->translations;
    const u8 *otherText[2];
    u32 otherLength[2] = {0, 0};
    int differs = 0;
    for (int i = 0; i < 2; i++) {
        otherText[i] = translatedText(&translations[i], id, &otherLength[i]);
        if (!otherText[i])
            otherLength[i] = 0;
        if (otherLength[i] && (otherLength[i] != length || memcmp(text, otherText[i], length)))
            differs = 1;
    }
    int noneInUse = translations[0].language < 0 && translations[1].language < 0;
    if (!differs && !noneInUse)
        goto end;

    packed = memAlloc((size_t)length + otherLength[0] + otherLength[1] + 128);
    if (!packed)
        goto end;
    u8 *to = append(packed, text, length);
    for (int i = 0; i < 2; i++)
        if (otherLength[i])
            to = appendPart(to, index, id, translations[i].language, otherText[i], otherLength[i]);
    if (noneInUse)
        to = appendPart(to, index, id, gameLanguage(), text, 0);
    *to = 0;
end:
    ReleaseSRWLockShared(&g_lock);
    return (char *)packed;
}

// ---- unpacking ----
typedef struct {
    const u8 *bytes; // 0 = no text
    u32 length;
    int language;
} Text;

typedef struct {
    Text texts[3]; // the game's text comes first
    int count;
    u32 table, id;
} StoredLine;

static int readHex(const char *text, int digits, u32 *value) {
    *value = 0;
    while (digits--) {
        char c = *text++;
        int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
        if (digit < 0)
            return 0;
        *value = *value << 4 | (u32)digit;
    }
    return 1;
}

static int unpack(const char *stored, const char *mark, StoredLine *line) { // 0 = not in the expected form
    memset(line, 0, sizeof *line);
    line->texts[line->count++] = (Text){(const u8 *)stored, (u32)(mark - stored), gameLanguage()};
    while (mark && line->count < 3) {
        const char *header = mark + MARK_LENGTH;
        if (lstrlenA(header) < HEADER_LENGTH + 7 || !readHex(header, 2, &line->table) ||
            !readHex(header + 2, 8, &line->id) || languageFromDigit(header[10]) < 0 || header[11] != '\'' ||
            header[12] != '>')
            return 0;
        const char *text = header + HEADER_LENGTH;
        mark = findMark(text);
        u32 length = mark ? (u32)(mark - text) : (u32)lstrlenA(text);
        if (length >= 7 && !memcmp(text + length - 7, "</font>", 7))
            length -= 7;
        if (length)
            line->texts[line->count++] = (Text){(const u8 *)text, length, languageFromDigit(header[10])};
    }
    return 1;
}

// ---- choosing the texts to show ----
// The text of a line in one language: from the packed line or, when the language was chosen after the line
// was packed, from its table. Caller holds g_lock.
static Text textIn(const StoredLine *line, int language) {
    for (int i = 0; i < line->count; i++)
        if (line->texts[i].language == language)
            return line->texts[i];
    if (line->table < g_tableCount)
        for (int i = 0; i < 2; i++) {
            const Translation *t = &g_tables[line->table].translations[i];
            if (t->language != language)
                continue;
            u32 length;
            const u8 *text = translatedText(t, line->id, &length);
            if (!text || !length)
                continue;
            int hasTag = 0; // <Alias=...> is replaced by a name only while the game loads a line
            for (u32 k = 0; k < length; k++)
                hasTag |= text[k] == '<';
            if (!hasTag)
                return (Text){text, length, language};
        }
    return (Text){0, 0, 0};
}

// Fills show[0] and show[1]. A text that is not available is replaced by another language of the packed line.
static void chooseTexts(const StoredLine *line, const int wanted[2], Text show[2]) {
    memset(show, 0, 2 * sizeof *show);
    for (int i = 0; i < 2 && wanted[i] >= 0; i++)
        show[i] = textIn(line, wanted[i]);
    for (int i = 0; i < 2 && wanted[i] >= 0; i++) {
        if (show[i].bytes)
            continue;
        const Text *other = &show[!i];
        for (int k = 0; k < line->count; k++) {
            const Text *text = &line->texts[k];
            if (text->language != wanted[!i] && (!other->bytes || text->language != other->language)) {
                show[i] = *text;
                break;
            }
        }
    }
    if (!show[0].bytes) {
        show[0] = show[1];
        show[1].bytes = 0;
    }
}

// ---- the text for the screen ----
static u8 *appendColored(u8 *to, const float *color, const void *text, u32 length) {
    char code[8];
    colorToText(code, color);
    to = appendText(to, "<font color='");
    to = appendText(to, code);
    to = appendText(to, "'>");
    to = append(to, text, length);
    return appendText(to, "</font>");
}

static u8 *appendSubtitle(u8 *to, const Settings *s, int isSecond, const Text *text) {
    if (s->showTags) {
        char tag[12];
        wsprintfA(tag, "[%s]", g_languages[text->language].tag);
        to = appendColored(to, s->colors[isSecond ? SECOND_TAG : FIRST_TAG], tag, lstrlenA(tag));
        to = appendText(to, " ");
    }
    if (isSecond || s->useFirstColor)
        return appendColored(to, s->colors[isSecond ? SECOND_TEXT : FIRST_TEXT], text->bytes, text->length);
    return append(to, text->bytes, text->length); // in the game's own colour
}

const char *chooseLanguageHint(void) {
    return g_menuAvailable ? "Choose the second subtitle's language: F1, Dual Subtitles"
                           : "Choose the second subtitle's language: SecondLanguage in DualSubtitles.ini";
}

NOINLINE char *renderLine(const char *stored, const char *mark, int firstOnly, u32 spaceInFront) {
    StoredLine line;
    if (!unpack(stored, mark, &line))
        return 0;
    char *result = 0;
    AcquireSRWLockShared(&g_lock);
    int wanted[2];
    Text show[2];
    chooseLanguages(&g_settings, &wanted[0], &wanted[1]);
    chooseTexts(&line, wanted, show);
    const Text *first = &show[0], *second = &show[1];
    if (first->bytes)
        result =
            memAlloc((size_t)spaceInFront + first->length + second->length + 256); // 256: tags and colours
    if (result) {
        u8 *to = (u8 *)result + spaceInFront;
        int showSecond = g_settings.enabled && !firstOnly;
        int same = first->length == second->length && second->bytes &&
                   !memcmp(first->bytes, second->bytes, first->length);
        if (showSecond && wanted[1] < 0) {
            const char *hint = chooseLanguageHint();
            to = append(to, first->bytes, first->length);
            to = appendText(to, "<br>");
            to = appendColored(to, g_settings.colors[SECOND_TEXT], hint, lstrlenA(hint));
        } else if (!showSecond || !second->bytes || same)
            to = append(to, first->bytes, first->length);
        else {
            to = appendSubtitle(to, &g_settings, 0, first);
            to = appendText(to, "<br>");
            to = appendSubtitle(to, &g_settings, 1, second);
        }
        *to = 0;
    }
    ReleaseSRWLockShared(&g_lock);
    return result;
}

// ---- the texts for the conversation panel ----
static char *withoutMarkup(const Text *text) {
    char *result = memAlloc((size_t)text->length + 1), *to = result;
    for (u32 i = 0; result && i < text->length; i++) {
        const u8 *at = text->bytes + i;
        u32 end = i;
        while (*at == '<' && end < text->length && text->bytes[end] != '>')
            end++;
        if (*at != '<' || end == text->length) { // a "<" that is never closed is not a tag
            *to++ = (char)*at;
            continue;
        }
        if (end - i >= 3 && !memcmp(at, "<br", 3))
            *to++ = '\n';
        i = end;
    }
    if (result)
        *to = 0;
    return result;
}

int plainTexts(const char *stored, const char *mark, char *texts[2], int languages[2]) {
    StoredLine line;
    int count = 0;
    AcquireSRWLockShared(&g_lock);
    Text show[2] = {{(const u8 *)stored, (u32)lstrlenA(stored), gameLanguage()}, {0, 0, 0}};
    if (mark && unpack(stored, mark, &line)) {
        int wanted[2];
        chooseLanguages(&g_settings, &wanted[0], &wanted[1]);
        chooseTexts(&line, wanted, show);
        int same = show[0].length == show[1].length && show[1].bytes &&
                   !memcmp(show[0].bytes, show[1].bytes, show[0].length);
        if (!g_settings.enabled || same)
            show[1].bytes = 0;
    }
    for (int i = 0; i < 2 && show[i].bytes; i++) {
        texts[count] = withoutMarkup(&show[i]);
        languages[count] = show[i].language;
        count += texts[count] != 0;
    }
    ReleaseSRWLockShared(&g_lock);
    return count;
}
