/*
 * compile.h: one Rust crate compiled for the driver (driver/job.cpp): lexed,
 * parsed, type checked and lowered to VIR by frontend/rust, then compiled by
 * the shared code generator.  What of the language it covers is in
 * doc/PLAN-rust.md.
 */
#ifndef VCC_FRONTEND_RUST_COMPILE_H
#define VCC_FRONTEND_RUST_COMPILE_H

#include <stddef.h>

#include <string_view>
#include <stdint.h>

#include "frontend/c/cc.h"
#include "frontend/pp/pp.h"

namespace rust
{

struct CompileOptions {
    /* the crate's root file, as the command line names it */
    const char *path = nullptr;
    /* its bytes when it is not read from path (standard input), or null */
    const char *text = nullptr;
    size_t text_length = 0;
    /* the directory relative paths are read from; null: the process's */
    const char *directory = nullptr;
    /* --sysroot: where core's own sources are looked for; null: nowhere, the
       stand-in's are used */
    const char *sysroot = nullptr;
    /* --edition, of the crate; the library's own have theirs */
    uint32_t edition = 2024;
    /* --cfg: a line for each, `name` or `name="value"` */
    std::string_view configuration;
    /* --crate-type=lib: `main` is not looked for */
    bool is_library = false;
    bool is_msvc = false; /* cfg(target_env = "msvc") */
    int errfd = 2;
};

/* 0 if the crate compiled, 1 after an error (reported on errfd).  Without
   code->emit the crate is only checked */
int compile(const CompileOptions &options, pp::Context *p,
            const cc::Options *code);

} // namespace rust
#endif
