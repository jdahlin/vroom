/*
 * compile.h: one Rust crate compiled for the library (vroom/compile.cpp): lexed,
 * parsed, type checked and lowered to VIR by frontend/rust, then compiled by
 * the shared code generator.  What of the language it covers is in
 * doc/PLAN-rust.md.
 */
#ifndef VCC_FRONTEND_RUST_COMPILE_H
#define VCC_FRONTEND_RUST_COMPILE_H

#include <stddef.h>

#include <array>
#include <optional>
#include <string_view>
#include <stdint.h>

#include "common/message.h"
#include "frontend/cplusplus/c/cc.h"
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
    Option = 'o',    /* --extern-option NAME=OPTION */
    Use = 'u',       /* --extern-use USER=NAME=CRATE */
    Variable = 'v',  /* --extern-env NAME=VARIABLE=VALUE */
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

/* what a crate's functions check as they run */
struct Checks {
    bool has_debug_assertions = false; /* cfg!(debug_assertions) */
    bool overflow = false;             /* arithmetic that overflows panics */
    bool contracts = false;            /* requires and ensures */
    bool misuse = false;               /* cfg!(ub_checks) */
    bool operator==(const Checks &) const = default;
};

/* ... as options say it, each `on` or `off`; what is not said is by another */
struct SaidChecks {
    std::optional<bool> debug_assertions, overflow, contracts, misuse;
};

/* what follows -Cname or -Zname; none: it is neither */
constexpr std::optional<bool> on_or_off(std::string_view text)
{
    if (text.empty() || text == "=on" || text == "=yes" || text == "=true" ||
        text == "=y")
        return true;
    if (text == "=off" || text == "=no" || text == "=false" || text == "=n")
        return false;
    return std::nullopt;
}

/* one of the options of SaidChecks; false: it is none, or has another value */
constexpr bool read_check(std::string_view option, SaidChecks &out)
{
    struct Row {
        std::string_view name;
        std::optional<bool> SaidChecks::*said;
    };
    constexpr std::array<Row, 4> rows{{
        {.name = "-Cdebug-assertions", .said = &SaidChecks::debug_assertions},
        {.name = "-Coverflow-checks", .said = &SaidChecks::overflow},
        {.name = "-Zcontract-checks", .said = &SaidChecks::contracts},
        {.name = "-Zub-checks", .said = &SaidChecks::misuse},
    }};
    for (const Row &row : rows) {
        if (!option.starts_with(row.name))
            continue;
        option.remove_prefix(row.name.size());
        out.*row.said = on_or_off(option);
        return (out.*row.said).has_value();
    }
    return false;
}

/* what {:?} writes: all, a derived one's names alone, or nothing */
enum class DebugFormat : uint8_t { Full, Shallow, None };

/* what of a program and its crates is made */
enum class MadePart : uint8_t { Program, OneCrate, StandardLibrary };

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
    /* -Zlibrary-image: where the library is kept once it has been read, or
       null */
    const char *library_image = nullptr;
    /* ... where the crates of `externals` are kept with it, or null */
    const char *crates_image = nullptr;
    /* -Zlibrary-object: the library compiled, which the program is linked with,
       or null */
    const char *library_object = nullptr;
    /* the objects of the other crates (library-object.h), or archives, which
       may have what their macros said, too: each a path and a NUL */
    std::string_view crate_objects;
    /* what the root crate's procedural macros say, for its archive
       (macro-answers.h); null: it is not kept */
    common::Buffer *macro_answers = nullptr;
    /* OneCrate: the root crate's functions, for other crates; without code->emit
       it alone is checked.  StandardLibrary: -Zbuild-library */
    MadePart part = MadePart::Program;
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
    Checks checks;
    /* --remap-path-prefix and --remap-path-scope: each as it is written, and a
       NUL */
    std::string_view paths;
    DebugFormat debug_format = DebugFormat::Full;
    bool is_msvc = false; /* cfg(target_env = "msvc") */
    /* who takes the messages; null: they are written to errfd */
    const common::MessageSink *messages = nullptr;
    int errfd = 2;
};

/* 0 if the crate compiled, 1 after an error (which is told).  Without
   code->emit the crate is only checked */
int compile(const CompileOptions &given, pp::Context *p,
            const cc::Options *code);

} // namespace rust
#endif
