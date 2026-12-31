/*
 * crate-record.h: what vrustc writes for a library, its .rlib and .rmeta.
 *
 * Purpose: vroom compiles a Rust program and all its crates at once, from their
 * sources.  So a library's file says how that crate is compiled: its root, its
 * options, what env!() has in it and the files of the crates it uses.  An .rlib
 * is an archive of that and of the crate's object, when it has one.
 * Boundary: the file's form.  Which crates a program needs is found by
 * rustc-crates.cpp.
 */
#ifndef VCC_COMMAND_CRATE_RECORD_H
#define VCC_COMMAND_CRATE_RECORD_H

#include <string_view>

#include "common/buffer.h"
#include "common/span.h"
#include "vroom/options.h"
#include "vroom/storage.h"

namespace command
{

/* --extern NAME=PATH; no path: a crate that comes with the compiler */
struct CrateUse {
    std::string_view name, path;
};

struct CrateVariable {
    std::string_view name, value;
};

struct Crate {
    std::string_view name;
    /* its name among all crates of a program: two versions of one crate have
       the same `name` */
    std::string_view id;
    std::string_view source; /* absolute, or as `directory` has it */
    std::string_view directory;
    vroom::RustEdition edition = vroom::RustEdition::Rust2015;
    bool debug_assertions = false, overflow_checks = false;
    common::VspanRange<const std::string_view> conditions;
    common::VspanRange<const vroom::RustRemap> remaps;
    common::VspanRange<const CrateVariable> variables;
    common::VspanRange<const CrateUse> uses;
    /* as the linker's command line has them: -L and -l, in order */
    common::VspanRange<const std::string_view> link_words;
};

void crate_record_write(const Crate &crate, common::Buffer &text);

/* `file` is the record or an archive with it.  false: it is no such file, or
   another vrustc's.  The strings are copied to `storage` */
[[nodiscard]] bool crate_record_read(std::string_view file,
                                     vroom::Storage &storage, Crate &crate);

} // namespace command
#endif
