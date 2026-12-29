#ifndef VCC_BIN_VTEST_SUITE_CODE_SIZE_DATA_H
#define VCC_BIN_VTEST_SUITE_CODE_SIZE_DATA_H

#include <array>
#include <stddef.h>
#include <stdint.h>

namespace vtest_suite::code_size
{

/* what is counted in a file's assembly */
enum class Kind : uint8_t {
    Instructions,
    Moves,    /* from one register to another */
    Frame,    /* loads from the frame and stores to it */
    Branches, /* conditional */
    Jumps,
    Calls,
    Extensions,       /* of a register with zeros */
    TestedExtensions, /* ... which the next instruction only tests */
    Aborts, /* calls of functions that report a failure and do not return */
    Count
};
constexpr size_t KINDS = static_cast<size_t>(Kind::Count);
using Counts = std::array<uint32_t, KINDS>;

/* clang's counts, written by `vtest code-size --bless` */
struct Reference {
    const char *name = nullptr;
    Counts counts = {};
};

} // namespace vtest_suite::code_size

#endif
