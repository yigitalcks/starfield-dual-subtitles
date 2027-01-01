#include "menu.h"
#include "freeze.h"
#include "history.h"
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

typedef struct { // the beginning of ImGuiViewport
    u32 id;
    int flags;
    Vec2 position, size;
} Viewport;

static struct { // for the conversation panel only; same order as PANEL_FUNCTION_NAMES
    void (*igSetNextWindowPos)(Vec2 position, int when, Vec2 pivot);
    void (*igSetNextWindowSize)(Vec2 size, int when);
    void (*igSetNextWindowBgAlpha)(float alpha);
    BOOLEAN (*igBegin)(const char *title, u8 *open, int flags);
    void (*igEnd)(void);
    BOOLEAN (*igBeginChild)(const char *id, Vec2 size, int childFlags, int flags);
    void (*igEndChild)(void);
    void (*igPushStyleVar)(int what, float value);
    void (*igPopStyleVar)(int count);
    void (*igPushTextWrapPos)(float x);
    void (*igPopTextWrapPos)(void);
    float (*igGetScrollY)(void);
    void (*igSetScrollY)(float y);
    void (*igSetScrollHereY)(float ratio);
    Viewport *(*igGetMainViewport)(void);
    long long (*RegisterHudElement)(void (*draw)(void)); // last: 0 = there is no panel
} g_panel;
static const char *const PANEL_FUNCTION_NAMES[] = {"igSetNextWindowPos",
                                                   "igSetNextWindowSize",
                                                   "igSetNextWindowBgAlpha",
                                                   "igBegin",
                                                   "igEnd",
                                                   "igBeginChild_Str",
                                                   "igEndChild",
                                                   "igPushStyleVar_Float",
                                                   "igPopStyleVar",
                                                   "igPushTextWrapPos",
                                                   "igPopTextWrapPos",
                                                   "igGetScrollY",
                                                   "igSetScrollY_Float",
                                                   "igSetScrollHereY",
                                                   "igGetMainViewport",
                                                   "RegisterHudElement"};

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
    int needsGameFont = 0, translation = NO_LANGUAGE, needsGlyphs = 0;
    for (int i = 0; i < 2; i++) {
        if (shown[i] < 0)
            continue;
        int isTranslation = shown[i] >= OFFICIAL_LANGUAGES, ownFont = g_languages[shown[i]].ownFont;
        needsGameFont |= shown[i] != game && ownFont;
        if (isTranslation && shown[i] != game)
            translation = shown[i];
        needsGlyphs |= isTranslation || ownFont || !lstrcmpA(g_languages[shown[i]].code, "pl");
    }
    if (needsGameFont)
        text("Japanese and Chinese need the game itself in that language, or a font mod with their "
             "characters.");
    if (translation >= 0) {
        char line[160];
        text("This translation is not part of the game. If letters are missing, install a font mod for it.");
        if (!g_languages[game].ownFont) { // the copy would take the game's own letters away
            wsprintfA(
                line,
                "If its font is installed: in Data\\Interface, copy fontconfig_%s.txt and name the copy "
                "fontconfig_%s.txt.",
                g_languages[translation].code, g_languages[game].code);
            text(line);
        }
    }
    if (needsGlyphs && s->showHistory && g_freeze.addTask && g_panel.RegisterHudElement) {
        text("If letters are missing in the conversation history: click Options (top left corner of this "
             "window),");
        text("Open Settings, Fonts, and turn on the language or Cyrillic under Glyph coverage.");
    }
    return changed;
}

static int drawKey(Settings *s, int which, const char *description) { // which: TOGGLE_KEY, FREEZE_KEY, ...
    int *key = &s->keys[which];
    char label[96], name[12]; // what follows ### is not shown, but tells ImGui which button it is
    int changed = 0;
    keyToText(name, *key);
    wsprintfA(label, "%s###key%d",
              g_waitingForKey == which ? "Press a letter, number, arrow or F key (Esc cancels)" : name,
              which);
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

// One subtitle as it looks in the game.
static void drawSubtitle(const Settings *s, int isSecond, int language, const char *line) {
    static const float GAME_COLOR[3] = {0.827f, 0.827f, 0.827f};
    if (s->showTags) {
        char tag[16];
        wsprintfA(tag, "[%s]", g_languages[language].tag);
        coloredText(s->colors[isSecond ? SECOND_TAG : FIRST_TAG], tag);
        sameLine();
    }
    coloredText(isSecond           ? s->colors[SECOND_TEXT]
                : s->useFirstColor ? s->colors[FIRST_TEXT]
                                   : GAME_COLOR,
                line);
}

static void drawPreviewLine(const Settings *s, int isSecond, int language) {
    char line[64];
    wsprintfA(line, "This line is %s.", g_languages[language].name);
    drawSubtitle(s, isSecond, language, line);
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

    int hasPanel = g_freeze.addTask && g_panel.RegisterHudElement;
    int changed = checkbox("Show second subtitle", &s.enabled);
    if (hasPanel) {
        sameLine();
        changed |= checkbox("Show conversation history while the game is frozen", &s.showHistory);
    }
    heading("LANGUAGES");
    changed |= drawLanguages(&s);
    heading("KEYS (click a key to change it)");
    changed |= drawKey(&s, TOGGLE_KEY, "Show / hide second subtitle");
    if (g_freeze.addTask)
        changed |= drawKey(&s, FREEZE_KEY, "Freeze / continue the game (subtitles stay on screen)");
    else
        text("Freezing the game is not available with this game version.");
    if (hasPanel) {
        changed |=
            drawKey(&s, HISTORY_KEY, "Open / close the conversation history (while the game is frozen)");
        changed |= drawKey(&s, UP_KEY, "Scroll the history up");
        changed |= drawKey(&s, DOWN_KEY, "Scroll the history down");
    }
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

// ---- the conversation panel ----
static Settings g_panelSettings; // only used by the thread that draws

static void drawRememberedLine(const char *stored, int isAnswer) {
    char *texts[2];
    int languages[2], count = plainTexts(stored, findMark(stored), texts, languages);
    for (int i = 0; i < count; i++) {
        if (isAnswer) {
            text(">");
            sameLine();
        }
        drawSubtitle(&g_panelSettings, i, languages[i], texts[i]);
        memFree(texts[i]);
    }
    text(""); // an empty line
}

static const char *panelTitle(void) { // in the language of the game; English for all others
    static const char *const TITLES[OFFICIAL_LANGUAGES] = {"Conversation history",
                                                           "Gesprächsverlauf",
                                                           "Historique de la conversation",
                                                           "Historial de la conversación",
                                                           "Cronologia della conversazione",
                                                           "Historia rozmowy",
                                                           "Histórico da conversa",
                                                           "会話履歴",
                                                           "对话历史"};
    int language = gameLanguage();
    return TITLES[language < OFFICIAL_LANGUAGES ? language : 0];
}

// The panel is only a picture on top of the game, and its keys are read here. A window of the framework that
// can be clicked would take mouse, cursor and keys away from the game, which locked up conversations.
static void appendKeyName(char *title, const Settings *s, int which, const char *format) {
    char name[12];
    keyToText(name, s->keys[which]);
    if (s->keys[which])
        wsprintfA(title + lstrlenA(title), format, name);
}

static int g_historyKeyWasHeld;

static void showPanel(int keyIsHeld, int direction) { // direction: 1 = scroll down, -1 = scroll up
    static int isOpen, wasShown;
    static u32 lastFrame;
    u32 now = GetTickCount(), passed = now - lastFrame; // milliseconds
    lastFrame = now;

    AcquireSRWLockShared(&g_lock);
    g_panelSettings = g_settings;
    ReleaseSRWLockShared(&g_lock);
    if (!g_frozen || !g_panelSettings.showHistory || !g_panelSettings.keys[HISTORY_KEY] ||
        !eachRememberedLine(0)) {
        wasShown = 0;
        return;
    }
    int toggled = keyIsHeld && !g_historyKeyWasHeld;
    g_historyKeyWasHeld = keyIsHeld;
    isOpen ^= toggled; // at first there is only the title; after that it stays as the user left it
    int isNew = toggled || !wasShown;
    wasShown = 1;

    enum { ALWAYS = 1 }; // when a value is set
    // no title bar, resizing, moving, scroll bar or saved position; takes no mouse, keys or focus
    enum { FLAGS = 1 | 2 | 4 | 8 | 256 | 512 | 4096 | 8192 | 1 << 16 | 1 << 17 };
    enum { LINES_FLAGS = 512 | 1 << 16 | 1 << 17, BORDERS = 1 }; // the same, but with a scroll bar
    const Viewport *screen = g_panel.igGetMainViewport();
    // On the left, beside the face of the speaker, and it ends above the subtitles: during a conversation
    // their lower edge is at about 72 % of the height, and four lines of text need up to 14 %.
    Vec2 position = {screen->position.x + screen->size.x * 0.02f,
                     screen->position.y + screen->size.y * 0.04f};
    g_panel.igSetNextWindowPos(position, ALWAYS, (Vec2){0, 0});
    g_panel.igSetNextWindowSize((Vec2){screen->size.x * 0.3f, 0}, ALWAYS); // 0: as high as its content
    g_panel.igSetNextWindowBgAlpha(0.6f);
    // ImGui learns the size and the scroll position from the frame before. The first frame still has the old
    // ones, so it is drawn practically invisible (not with 0: then ImGui would not lay out the text).
    enum { ALPHA = 0 };
    g_panel.igPushStyleVar(ALPHA, isNew ? 0.01f : 1.0f);
    if (g_panel.igBegin("###DualSubtitlesHistory", 0, FLAGS)) {
        char title[128] = "";
        appendKeyName(title, &g_panelSettings, HISTORY_KEY, "[%s] ");
        lstrcatA(title, panelTitle());
        if (isOpen) {
            appendKeyName(title, &g_panelSettings, UP_KEY, "   [%s]");
            appendKeyName(title, &g_panelSettings, DOWN_KEY, "   [%s]");
        }
        text(title);
        if (isOpen) {
            g_panel.igSetNextWindowBgAlpha(0); // the lines have no background of their own
            if (g_panel.igBeginChild("lines", (Vec2){0, screen->size.y * 0.45f}, BORDERS, LINES_FLAGS)) {
                g_panel.igPushTextWrapPos(0); // wrap at the edge of the panel
                eachRememberedLine(drawRememberedLine);
                g_panel.igPopTextWrapPos();
                if (isNew)
                    g_panel.igSetScrollHereY(1); // begin at the newest line, which is at the bottom
                else if (direction)              // half the height of the screen per second
                    g_panel.igSetScrollY(g_panel.igGetScrollY() +
                                         (float)direction * (float)passed * screen->size.y / 2000);
            }
            g_panel.igEndChild();
        }
    }
    g_panel.igEnd();
    g_panel.igPopStyleVar(1);
}

static void drawPanel(void) { // in every frame
    if (!g_frozen) {
        showPanel(0, 0);
        return; // the keys are of no interest
    }
    int choosing = g_waitingForKey >= 0, keys[KEY_COUNT]; // read before the keys: a new one is stored first
    AcquireSRWLockShared(&g_lock);
    memcpy(keys, g_settings.keys, sizeof keys);
    ReleaseSRWLockShared(&g_lock);
    if (choosing) // a key that is pressed on the settings page must not open or close the panel
        g_historyKeyWasHeld = 1;
    showPanel(choosing || isKeyHeld(keys[HISTORY_KEY]), isKeyHeld(keys[DOWN_KEY]) - isKeyHeld(keys[UP_KEY]));
}

// ---- connecting to the framework ----
static int findFunctions(HMODULE framework, void *functions, const char *const names[], int count) {
    for (int i = 0; i < count; i++) {
        void *function = (void *)GetProcAddress(framework, names[i]);
        if (!function) {
            logLine("SFSE Menu Framework has no %s", names[i]);
            return 0;
        }
        ((void **)functions)[i] = function;
    }
    return 1;
}

void addMenu(void) {
    HMODULE framework = GetModuleHandleW(L"SFSEMenuFramework.dll");
    if (!framework) {
        logLine("SFSE Menu Framework is not installed: no in-game settings page");
        return;
    }
    if (!findFunctions(framework, &g_ui, FUNCTION_NAMES, COUNT(FUNCTION_NAMES))) {
        logLine("No in-game settings page");
        return;
    }
    g_ui.AddSectionItem("Dual Subtitles/Settings", drawPage);
    g_menuAvailable = 1;
    logLine("Settings page added to SFSE Menu Framework");
    if (findFunctions(framework, &g_panel, PANEL_FUNCTION_NAMES, COUNT(PANEL_FUNCTION_NAMES)))
        g_panel.RegisterHudElement(drawPanel);
    else
        logLine("No conversation panel");
}
