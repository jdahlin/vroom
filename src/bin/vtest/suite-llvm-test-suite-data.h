#ifndef VCC_BIN_VTEST_SUITE_LLVM_TEST_SUITE_DATA_H
#define VCC_BIN_VTEST_SUITE_LLVM_TEST_SUITE_DATA_H

#include <array>

namespace vtest_suite::speed_reference
{

constexpr int LEVELS = 3; /* -O0, -O1, -O2 */

/* what clang's build of a program does, by level: written by `vtest llvm-test-suite --bless` */
struct Reference {
    const char *path = nullptr;
    std::array<double, LEVELS> instructions = {}, cycles = {};
    const char *output =
        nullptr; /* the MD5 of its output, the same at every level */
};

} // namespace vtest_suite::speed_reference

#endif
