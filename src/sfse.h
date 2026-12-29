// The part of SFSE's plugin interface that is used here (sfse/PluginAPI.h in SFSE's source code).
#pragma once
#include "common.h"

typedef struct { // SFSE reads this from the DLL before it loads the plugin
    u32 dataVersion, pluginVersion;
    char name[256], author[256];
    u32 addressIndependence, structureIndependence, compatibleVersions[16];
    u32 seVersionRequired, reservedNonBreaking, reservedBreaking;
} SFSEPluginVersionData;

enum { SFSE_MESSAGING = 1, SFSE_TASKS = 4 }; // for QueryInterface

typedef struct {
    u32 sfse, runtime, version;
    void *(*QueryInterface)(u32 id);
    u32 (*GetPluginHandle)(void);
} SFSEInterface;

enum { SFSE_ALL_PLUGINS_LOADED = 0, SFSE_BEFORE_LOADING_SAVE = 6 }; // SFSEMessage.type

typedef struct {
    const char *sender;
    u32 type, length;
    void *data;
} SFSEMessage;

typedef struct {
    u32 version;
    BOOLEAN (*RegisterListener)(u32 plugin, const char *sender, void (*listener)(SFSEMessage *));
} SFSEMessaging;

// A task is a C++ object with two virtual functions, Run and Destroy. In memory that is a pointer to a list
// of two functions. Tasks are never freed here, so Destroy has nothing to do.
typedef struct {
    void (*const *functions)(void *task);
} Task;
void nothingToDestroy(void *task);
// clang-format off
#define NEW_TASK(run) {(void (*const[])(void *)){run, nothingToDestroy}}
// clang-format on

typedef void (*AddTaskFn)(Task *task); // runs the task on the game's main thread
typedef struct {
    u32 version;
    AddTaskFn AddTask;
} SFSETasks;
