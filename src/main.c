// Dual Subtitles for Starfield - SFSE plugin. This file is where it starts.
//
//   archive.c    reads dialogue tables from the game's .ba2 archives, and finds installed translations
//   tables.c     keeps them next to the tables the game itself has loaded
//   lines.c      packs all languages of a line into one text, and unpacks it for the screen
//   hooks.c      connects this to the game: tables, single lines, texts for the user interface
//   freeze.c     freezes the game while the subtitles stay
//   history.c    remembers the lines of a conversation
//   languages.c  which languages are shown and loaded
//   settings.c   settings and their file
//   menu.c       settings page in the game, and the panel with the conversation so far
//   keys.c       background thread: keys, language changes, saving
//   memory.c     finds and changes code of the running game
//   common.c     memory, log
//
// Nothing is written to disk except the log and the settings file.
#include <shlobj.h>
#include "archive.h"
#include "freeze.h"
#include "hooks.h"
#include "keys.h"
#include "menu.h"
#include "sfse.h"

// VERSION ("1.6.1") and PLUGIN_VERSION (10601) come from build.sh.

__declspec(dllexport) SFSEPluginVersionData SFSEPlugin_Version = {
    .dataVersion = 1,
    .pluginVersion = PLUGIN_VERSION,
    .name = "DualSubtitles",
    .author = "DualSubtitles",
    .addressIndependence = 1,   // finds functions by signature
    .structureIndependence = 1, // the few game structures used are checked while searching for the functions
};

static void onMessage(SFSEMessage *message) {
    if (!message)
        return;
    if (message->type == SFSE_ALL_PLUGINS_LOADED)
        addMenu();
    if (message->type == SFSE_BEFORE_LOADING_SAVE && g_frozen)
        setFrozen(0);
}

static void cutToFolder(wchar_t *path) { // removes what follows the last slash
    int i = lstrlenW(path);
    while (i && path[i - 1] != '\\' && path[i - 1] != '/')
        i--;
    path[i] = 0;
}

NOINLINE static void setUpFiles(void) {
    GetModuleFileNameW(0, g_dataDir, MAX_PATH);
    cutToFolder(g_dataDir);
    lstrcatW(g_dataDir, L"Data\\");

    wchar_t documents[MAX_PATH];
    if (SHGetFolderPathW(0, CSIDL_PERSONAL, 0, 0, documents) == S_OK) {
        static const wchar_t *const FOLDERS[] = {L"\\My Games", L"\\Starfield", L"\\SFSE"};
        wchar_t folder[MAX_PATH * 2];
        lstrcpyW(folder, documents);
        for (int i = 0; i < 3; i++) {
            lstrcatW(folder, FOLDERS[i]);
            CreateDirectoryW(folder, 0);
            if (i == 1) { // ...\My Games\Starfield
                lstrcpyW(g_documentsDataDir, folder);
                lstrcatW(g_documentsDataDir, L"\\Data\\");
            }
        }
        lstrcpyW(g_settingsPath, folder);
        lstrcatW(g_settingsPath, L"\\DualSubtitles.ini");
        lstrcatW(folder, L"\\Logs");
        CreateDirectoryW(folder, 0);
        lstrcpyW(g_logPath, folder);
        lstrcatW(g_logPath, L"\\DualSubtitles.log");
        DeleteFileW(g_logPath); // a new log for every start
    }
    findInstalledTranslations(); // before the settings, which may name one of them
    loadSettings();
    if (g_settingsPath[0] && GetFileAttributesW(g_settingsPath) == INVALID_FILE_ATTRIBUTES)
        g_settingsChanged = 1; // first start: write the file, so that it can be edited
}

__declspec(dllexport) BOOLEAN SFSEPlugin_Load(const SFSEInterface *sfse) {
    setUpFiles();
    u8 *game = (u8 *)GetModuleHandleW(0);

    TextFunctions functions;
    if (!findTextFunctions(game, &functions)) {
        logLine("This game version is not supported; subtitles are left unchanged");
        return 0;
    }
    if (!installTextHooks(&functions)) {
        logLine("Could not install the hooks; subtitles are left unchanged");
        return 1; // not 0: SFSE would then unload this DLL, although the game may already jump into it
    }

    SFSETasks *tasks = sfse->QueryInterface(SFSE_TASKS);
    if (tasks && tasks->AddTask && findFreezeFunctions(game) && hookSubtitleUpdate())
        g_freeze.addTask = tasks->AddTask;
    else
        logLine("Freeze key: not available with this game version");
    if (g_freeze.addTask && !hookReadAnswer(findReadAnswer(game)))
        logLine("The player's answers are not part of the conversation panel with this game version");

    HANDLE thread = CreateThread(0, 0, backgroundThread, 0, 0, 0);
    if (thread)
        CloseHandle(thread);

    SFSEMessaging *messaging = sfse->QueryInterface(SFSE_MESSAGING);
    if (!messaging || !messaging->RegisterListener(sfse->GetPluginHandle(), "SFSE", onMessage))
        logLine("No SFSE messages: no in-game settings page");
    logLine("Dual Subtitles " VERSION " ready");
    return 1;
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, void *reserved) {
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH)
        DisableThreadLibraryCalls(instance);
    return TRUE;
}
