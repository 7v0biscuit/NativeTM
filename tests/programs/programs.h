// Synthetic MIPS test programs used by the end-to-end recompiler tests.
#pragma once
#include <string>
#include <vector>

#include "../recomp/exe_builder.h"

std::vector<std::string> program_names();
// Builds the named program. Each program checks its own results and returns
// the number of failed checks in v0 (0 = all good).
bool build_program(const std::string& name, ExeSpec& out);
