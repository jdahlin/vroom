/*
 * compile.h: one Rust crate compiled for the library (vroom/compile.cpp): lexed,
 * parsed, type checked and lowered to VIR by frontend/rust, then compiled by
 * the shared code generator.  What of the language it covers is in
 * doc/PLAN-rust.md.
 */
#ifndef VCC_FRONTEND_RUST_COMPILE_H
#define VCC_FRONTEND_RUST_COMPILE_H

#include <stddef.h>

#include <string_view>
#include <stdint.h>

#include "common/message.h"
#include "frontend/c/cc.h"
#include "frontend/pp/pp.h"

namespace rust
{

constexpr bool is_edition(int year)
{
    return year == 2015 || year == 2018 || year == 2021 || year == 2024;
}

/* what the first byte of one of CompileOptions::externals says it is */
enum class ExternalOption : char {
    Path = 'p',      /* --extern NAME=FILE */
    Edition = 'e',   /* --extern-edition NAME=EDITION */
    Condition = 'c', /* --extern-cfg NAME=SPEC */
};

/* ... and one of CompileOptions::levels */
enum class LevelOption : char {
    Allow = 'a',   /* --allow LINT */
    Warn = 'w',    /* --warn LINT */
    Deny = 'd',    /* --deny LINT */
    Forbid = 'f',  /* --forbid LINT */
    Always = 'o',  /* --force-warn LINT: whatever else is said */
    Highest = 'c', /* --cap-lints LEVEL */
};

/* what {:?} writes: all, a derived one's names alone, or nothing */
enum class DebugFormat : uint8_t { Full, Shallow, None };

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
    /* --cfg: each `name` or `name="value"`, and a NUL */
    std::string_view configuration;
    /* -Zcrate-attr=: each `name(...)` of a #![name(...)], and a NUL */
    std::string_view attributes;
    /* the crates compiled with it: each an ExternalOption's byte, what follows
       the option, and a NUL */
    std::string_view externals;
    /* how much is made of the lints: each a LevelOption's byte, what follows
       the option, and a NUL */
    std::string_view levels;
    /* --crate-type=lib: `main` is not looked for */
    bool is_library = false;
    /* --crate-type=proc-macro: a program that expands the crate's macros for a
       compiler */
    bool is_macros = false;
    /* --test: a program that runs the crate's #[test] functions */
    bool is_test = false;
    bool panic_aborts = false; /* -Cpanic=abort */
    /* cfg!(debug_assertions), and whether arithmetic panics on overflow */
    bool has_debug_assertions = false, checks_overflow = false;
    bool checks_contracts = false; /* requires and ensures */
    bool has_ub_checks = false;    /* cfg!(ub_checks) */
    DebugFormat debug_format = DebugFormat::Full;
    bool is_msvc = false; /* cfg(target_env = "msvc") */
    /* who takes the messages; null: they are written to errfd */
    const common::MessageSink *messages = nullptr;
    int errfd = 2;
};

/* 0 if the crate compiled, 1 after an error (which is told).  Without
   code->emit the crate is only checked */
int compile(const CompileOptions &options, pp::Context *p,
            const cc::Options *code);

} // namespace rust
#endif
