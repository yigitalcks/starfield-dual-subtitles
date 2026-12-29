// Finding and changing code inside the running game.
#pragma once
#include "common.h"

// A signature is a list of machine code bytes that occurs only once in the game. It is searched for at every
// start, because the address of a function changes with each game update while its first bytes usually stay
// the same. ANY stands for a byte that may differ, such as part of an address.
#define ANY 0x100

// The one place in [start, start + size) that matches, or 0 when there is none or more than one.
u8 *findSignature(u8 *start, size_t size, const u16 *signature, size_t length);
#define FIND(start, size, signature) findSignature(start, size, signature, COUNT(signature))

// A section of the game's exe: ".text" holds code, ".rdata" constants, ".data" variables.
int findSection(u8 *module, const char *name, u8 **start, size_t *size);

// x64 code refers to other places by their distance from the end of the instruction. These two undo that.
u8 *callTarget(u8 *call);    // the function called by a 5-byte "call" (e8 + distance)
u8 **variableOfMov(u8 *mov); // the variable read by a 7-byte "mov reg, [rip + distance]"

// Makes a game function jump to ours. Returns a pointer that still runs the original one, or 0.
// Its first "length" bytes are overwritten. They must be at least JUMP_SIZE, end at the end of an
// instruction, and must not contain anything that depends on its own address (call, jmp, [rip + ...]).
#define JUMP_SIZE 14
void *hookFunction(u8 *function, u32 length, void *ours);
void writeJump(u8 *at, void *to); // writes JUMP_SIZE bytes
