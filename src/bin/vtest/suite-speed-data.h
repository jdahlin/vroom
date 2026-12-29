#ifndef VCC_BIN_VTEST_SUITE_SPEED_DATA_H
#define VCC_BIN_VTEST_SUITE_SPEED_DATA_H

#include <array>

namespace vtest_suite::speed_reference
{

constexpr int LEVELS = 3; /* -O0, -O1, -O2 */

/* what a compiler's build of a program does, by level */
struct Side {
    std::array<double, LEVELS> instructions = {}, cycles = {};
};

/* written by `vtest speed --bless` */
struct Reference {
    const char *name = nullptr;
    Side clang, gcc;
    const char *output =
        nullptr; /* the MD5 of its output, the same at every level */
};

} // namespace vtest_suite::speed_reference

#endif
