// Finding the functions in a PS-X EXE.
#pragma once
#include <cstdint>
#include <vector>

#include "exe.h"

struct Function {
    uint32_t start = 0;
    uint32_t end = 0;  // exclusive
};

// Traces code from the entry point and extra_entries, following branches,
// jumps and calls. Functions reached only through pointers are found by their
// prologue (addiu sp, sp, -N) or must be listed in extra_entries.
// Returns functions sorted by start address, without overlaps.
std::vector<Function> discover_functions(const PsxExe& exe, const std::vector<uint32_t>& extra_entries);
