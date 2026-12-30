/*
 * clang-unseen.h: clang's options that are taken in silence.
 *
 * Purpose: what a build passes to every compiler and nobody can see the lack of:
 * it asks for what vroom does anyway, or tells a part of clang that vroom has not
 * (a second assembler, LLVM's passes and values) how to work.
 * Boundary: one whose absence shows in the output, a message or the speed is not
 * here: it is implemented, or warned about (clang-unimplemented.h), or unknown.
 */
#ifndef VCC_COMMAND_CLANG_UNSEEN_H
#define VCC_COMMAND_CLANG_UNSEEN_H

#include "clang-reading.h"
#include "option-effects.h"

namespace command::clang
{

/* behind -f; Row::toggle has the -fno- form too */
static constexpr OptionTable unseen_features(
    "-f",
    std::to_array<Option<Reading>>({
        /* one program is the compiler and the assembler */
        Row::toggle("integrated-as", nullptr),
        Row::toggle("integrated-cc1", nullptr),
        Row::toggle("temp-file", nullptr),
        Row::toggle("verbose-asm", nullptr),
        /* no comment names the compiler, as with -Qn */
        Row::toggle("ident", nullptr),
        /* sections of one name are told apart by it or by their number: the
           size of an object's string table */
        Row::toggle("unique-section-names", nullptr),
        /* a crash is told where it happens, without files to send */
        Row::equals_or_alone("crash-diagnostics", nullptr).or_off(),
        Row::equals("crash-diagnostics-dir", nullptr),
        /* messages are not broken into lines */
        Row::equals("message-length", nullptr),
        /* more words in warnings that only LLVM's back end gives */
        Row::toggle("diagnostics-show-inlining-chain", nullptr),
        /* refuses what is valid C++: the program means the same */
        Row::toggle("complete-member-pointers", nullptr),
        /* the name of a module map's module: headers are read as text */
        Row::equals("module-name", nullptr),
        /* a trap that a handler throws from: clang does nothing with it */
        Row::toggle("non-call-exceptions", nullptr),
        /* LLVM's values, passes and link-time optimization */
        Row::toggle("discard-value-names", nullptr),
        Row::toggle("split-lto-unit", nullptr),
        Row::toggle("fat-lto-objects", nullptr),
        Row::toggle("whole-program-vtables", nullptr),
        Row::toggle("virtual-function-elimination", nullptr),
        Row::toggle("strict-vtable-pointers", nullptr),
        Row::toggle("assumptions", nullptr),
        Row::toggle("lifetime-dse", nullptr),
        /* a table that lets lld's --icf=safe do more */
        Row::toggle("addrsig", nullptr),
        /* what a sanitizer does when there is one: -fsanitize= has warned */
        Row::equals_or_alone("sanitize-recover", nullptr),
        Row::equals_or_alone("no-sanitize-recover", nullptr),
        Row::equals("sanitize-ignorelist", nullptr),
        Row::equals("sanitize-blacklist", nullptr),
        Row::toggle("sanitize-address-use-after-scope", nullptr),
        Row::equals("sanitize-ignore-for-ubsan-feature", nullptr),
        Row::equals_or_alone("sanitize-memory-track-origins", nullptr).or_off(),
    }));

} // namespace command::clang
#endif
