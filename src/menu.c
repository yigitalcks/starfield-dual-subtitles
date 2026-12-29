#include "menu.h"
#include "freeze.h"
#include "keys.h"
#include "languages.h"
#include "lines.h"

int g_menuAvailable;

// ---- functions of SFSE Menu Framework ----
// It passes on the functions of Dear ImGui, a library for simple user interfaces. The whole page is drawn
// anew in every frame, and a function such as igButton returns 1 in the frame in which its button was
// clicked.
typedef struct {
    float x, y;
} Vec2;
typedef struct {
    float x, y, z, w;
} Vec4;

static struct { // same order as FUNCTION_NAMES
    void (*AddSectionItem)(const char *path, void (*draw)(void));
    BOOLEAN (*igCheckbox)(const char *label, u8 *checked);
    BOOLEAN (*igCombo)(const char *label, int *item, const char *const items[], int count, int height);
    BOOLEAN (*igColorEdit3)(const char *label, float *color, int flags);
    void (*igText)(const char *text, const char *end);
    BOOLEAN (*igButton)(const char *label, Vec2 size);
    void (*igSameLine)(float offset, float spacing);
    void (*igSeparator)(void);
    void (*igPushColor)(int what, Vec4 color);
    void (*igPopColor)(int count);
} g_ui;
static const char *const FUNCTION_NAMES[] = {
    "AddSectionItem", "igCheckbox", "igCombo_Str_arr", "igColorEdit3",          "igTextUnformatted",
    "igButton",       "igSameLine", "igSeparator",     "igPushStyleColor_Vec4", "igPopStyleColor"};

// ---- small building blocks ----
// Those that return a number return 1 when the user changed something.
static void text(const char *t) {
    g_ui.igText(t, 0);
}

static void coloredText(const float *color, const char *t) {
    g_ui.igPushColor(0, (Vec4){color[0], color[1], color[2], 1.0f});
    text(t);
    g_ui.igPopColor(1);
}

static void heading(const char *t) {
    g_ui.igSeparator();
    text(t);
}

static void sameLine(void) {
    g_ui.igSameLine(0, -1);
}

static int button(const char *label) {
    return g_ui.igButton(label, (Vec2){0, 0});
}

static int checkbox(const char *label, int *value) {
    u8 checked = *value != 0;
    if (!g_ui.igCheckbox(label, &checked))
        return 0;
    *value = checked;
    return 1;
}

static int colorPicker(const char *label, float *color) {
    return g_ui.igColorEdit3(label, color, 0) != 0;
}

// ---- parts of the page ----
// The language of each subtitle. Picking the language of the other one swaps the two.
static int drawLanguages(Settings *s) {
    static int refused; // the first subtitle's language was picked for the second, which had none yet
    int *setting[2] = {&s->first, &s->second}, shown[2], changed = 0, game = gameLanguage();
    chooseLanguages(s, &shown[0], &shown[1]);
    for (int i = 0; i < 2; i++) {
        const char *items[MAX_LANGUAGES + 1];
        int extra = shown[i] < 0, item = extra ? 0 : shown[i]; // extra: one more item in front
        if (extra)
            items[0] = "Choose a language";
        for (int k = 0; k < g_languageCount; k++)
            items[k + extra] = g_languages[k].name;
        if (!g_ui.igCombo(i ? "Second subtitle" : "First subtitle", &item, items, g_languageCount + extra,
                          -1))
            continue;
        int picked = item - extra;
        if (picked < 0 || picked >= g_languageCount)
            continue;
        refused = i && extra && picked == shown[0];
        if (refused)
            continue;
        if (picked == shown[!i])
            *setting[!i] = shown[!i] = shown[i];
        else if (i)
            s->enabled = 1; // a new second language is meant to be seen
        *setting[i] = shown[i] = picked;
        changed = 1;
    }
    if (refused)
        text("This is already the language of the first subtitle. Choose another one.");
    if (shown[1] >= 0 && button("Swap first and second")) {
        s->first = shown[1];
        s->second = shown[0];
        changed = 1;
    }
    int needsGameFont = 0, isTranslation = 0;
    for (int i = 0; i < 2; i++) {
        needsGameFont |= shown[i] >= 0 && shown[i] != game && g_languages[shown[i]].ownFont;
        isTranslation |= shown[i] >= OFFICIAL_LANGUAGES;
    }
    if (needsGameFont)
        text("Japanese and Chinese need the game itself in that language: its normal font has no such "
             "characters.");
    if (isTranslation)
        text("This translation is not part of the game. If letters are missing, install a font mod for it.");
    return changed;
}

static int drawKey(int which, int *key, const char *description) { // which: TOGGLE_KEY or FREEZE_KEY
    char label[96], name[8]; // what follows ### is not shown, but tells ImGui which button it is
    int changed = 0;
    keyToText(name, *key);
    wsprintfA(label, "%s###key%d",
              g_waitingForKey == which ? "Press a key: A-Z, 0-9, F1-F24 (Esc cancels)" : name, which);
    if (button(label))
        InterlockedExchange(&g_waitingForKey, which);
    sameLine();
    text(description);
    if (*key) {
        sameLine();
        wsprintfA(label, "Remove###clear%d", which);
        if (button(label)) {
            *key = 0;
            changed = 1;
        }
    }
    return changed;
}

static int drawColors(Settings *s) {
    int changed = checkbox("Show language tags, such as [EN] and [DE]", &s->showTags);
    if (s->showTags)
        changed |= colorPicker("First subtitle: language tag###tn", s->colors[FIRST_TAG]);
    changed |= checkbox("Change the text colour of the first subtitle", &s->useFirstColor);
    if (s->useFirstColor)
        changed |= colorPicker("First subtitle: text###tt", s->colors[FIRST_TEXT]);
    if (s->showTags)
        changed |= colorPicker("Second subtitle: language tag###bn", s->colors[SECOND_TAG]);
    changed |= colorPicker("Second subtitle: text###bt", s->colors[SECOND_TEXT]);
    return changed;
}

static void drawPreviewLine(const Settings *s, int isSecond, int language) {
    static const float GAME_COLOR[3] = {0.827f, 0.827f, 0.827f};
    char line[64];
    if (s->showTags) {
        wsprintfA(line, "[%s]", g_languages[language].tag);
        coloredText(s->colors[isSecond ? SECOND_TAG : FIRST_TAG], line);
        sameLine();
    }
    wsprintfA(line, "This line is %s.", g_languages[language].name);
    coloredText(isSecond           ? s->colors[SECOND_TEXT]
                : s->useFirstColor ? s->colors[FIRST_TEXT]
                                   : GAME_COLOR,
                line);
}

static void drawPreview(const Settings *s) {
    int first, second;
    chooseLanguages(s, &first, &second);
    if (s->enabled && second >= 0) {
        drawPreviewLine(s, 0, first);
        drawPreviewLine(s, 1, second);
        return;
    }
    char line[64]; // a single line has the game's own look
    wsprintfA(line, "This line is %s.", g_languages[first].name);
    text(line);
    if (s->enabled)
        coloredText(s->colors[SECOND_TEXT], chooseLanguageHint());
    else
        text("(The second subtitle is off.)");
}

// ---- the page ----
static void drawPage(void) { // works on a copy, which replaces the settings when something changed
    AcquireSRWLockShared(&g_lock);
    Settings s = g_settings;
    ReleaseSRWLockShared(&g_lock);

    int changed = checkbox("Show second subtitle", &s.enabled);
    heading("LANGUAGES");
    changed |= drawLanguages(&s);
    heading("KEYS (click a key to change it)");
    changed |= drawKey(TOGGLE_KEY, &s.toggleKey, "Show / hide second subtitle");
    if (g_freeze.addTask)
        changed |= drawKey(FREEZE_KEY, &s.freezeKey, "Freeze / continue the game (subtitles stay on screen)");
    else
        text("Freezing the game is not available with this game version.");
    heading("COLOURS");
    changed |= drawColors(&s);
    heading("PREVIEW");
    drawPreview(&s);
    heading("Changes are saved automatically and show from the next subtitle on.");
    if (button("Reset to defaults")) {
        s = DEFAULT_SETTINGS;
        changed = 1;
    }

    if (changed) {
        AcquireSRWLockExclusive(&g_lock);
        g_settings = s;
        ReleaseSRWLockExclusive(&g_lock);
        InterlockedExchange(&g_settingsChanged, 1);
    }
}

void addMenu(void) {
    HMODULE framework = GetModuleHandleW(L"SFSEMenuFramework.dll");
    if (!framework) {
        logLine("SFSE Menu Framework is not installed: no in-game settings page");
        return;
    }
    void **functions = (void **)&g_ui;
    for (int i = 0; i < (int)COUNT(FUNCTION_NAMES); i++) {
        functions[i] = (void *)GetProcAddress(framework, FUNCTION_NAMES[i]);
        if (!functions[i]) {
            logLine("SFSE Menu Framework has no %s: no in-game settings page", FUNCTION_NAMES[i]);
            return;
        }
    }
    g_ui.AddSectionItem("Dual Subtitles/Settings", drawPage);
    g_menuAvailable = 1;
    logLine("Settings page added to SFSE Menu Framework");
}
