#include "memory.h"

u8 *findSignature(u8 *start, size_t size, const u16 *signature, size_t length) {
    u8 *found = 0;
    for (size_t i = 0; i + length <= size; i++) {
        if (start[i] != signature[0])
            continue;
        size_t k = 1;
        while (k < length && (signature[k] == ANY || start[i + k] == signature[k]))
            k++;
        if (k == length) {
            if (found)
                return 0; // a second match: we cannot know which one is right
            found = start + i;
        }
    }
    return found;
}

int findSection(u8 *module, const char *name, u8 **start, size_t *size) {
    IMAGE_NT_HEADERS64 *headers = (void *)(module + ((IMAGE_DOS_HEADER *)module)->e_lfanew);
    IMAGE_SECTION_HEADER *section = IMAGE_FIRST_SECTION(headers);
    for (int i = 0; i < headers->FileHeader.NumberOfSections; i++, section++)
        if (!memcmp(section->Name, name, lstrlenA(name) + 1)) {
            *start = module + section->VirtualAddress;
            *size = section->Misc.VirtualSize;
            return 1;
        }
    return 0;
}

u8 *callTarget(u8 *call) {
    return call + 5 + *(int *)(call + 1);
}

u8 **variableOfMov(u8 *mov) {
    return (u8 **)(mov + 7 + *(int *)(mov + 3));
}

void writeJump(u8 *at, void *to) { // jmp [rip + 0], followed by the address itself
    at[0] = 0xff;
    at[1] = 0x25;
    *(u32 *)(at + 2) = 0;
    *(u64 *)(at + 6) = (u64)to;
}

// Before:  function:   [first bytes][rest]
// After:   function:   [jump to ours][rest]
//          trampoline: [first bytes][jump to rest]     <- returned, "the original function"
void *hookFunction(u8 *function, u32 length, void *ours) {
    u8 *trampoline = VirtualAlloc(0, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!trampoline)
        return 0;
    memcpy(trampoline, function, length);
    writeJump(trampoline + length, function + length);

    DWORD oldProtection; // code is normally read-only
    if (!VirtualProtect(function, length, PAGE_EXECUTE_READWRITE, &oldProtection)) {
        VirtualFree(trampoline, 0, MEM_RELEASE);
        return 0;
    }
    writeJump(function, ours);
    for (u32 i = JUMP_SIZE; i < length; i++)
        function[i] = 0x90; // nop
    VirtualProtect(function, length, oldProtection, &oldProtection);
    FlushInstructionCache(GetCurrentProcess(), function, length);
    return trampoline;
}
