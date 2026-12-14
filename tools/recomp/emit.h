// Writing recompiled functions as C source files.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "analysis.h"
#include "exe.h"

struct EmitOptions {
    std::vector<uint32_t> skip;        // functions replaced by a logging stub
    size_t functions_per_file = 200;
};

// Writes recomp.h, recomp_funcs.c, recomp_code_NNN.c and recomp_all.c into out_dir.
bool emit_c(const PsxExe& exe, const std::vector<Function>& functions, const std::string& out_dir,
            const EmitOptions& options, std::string& err);
