/*
 * The Itanium ABI's __cxa_pure_virtual, which fills a pure virtual function's
 * virtual table slot (https://itanium-cxx-abi.github.io/cxx-abi/abi.html,
 * 3.2.6), so that vcc's tools need no C++ library at link time.
 */
#include <stddef.h>
#include "port/fd.h"
#include <stdlib.h>

// NOLINTNEXTLINE(readability-identifier-naming)
extern "C" [[noreturn]] void __cxa_pure_virtual();

// (the name is the ABI's)
// NOLINTNEXTLINE(readability-identifier-naming)
extern "C" void __cxa_pure_virtual()
{
    static constexpr char message[] =
        "vcc: a pure virtual function was called\n";
    ptrdiff_t written = port::file_write_bytes(2, message, sizeof message - 1);
    static_cast<void>(written);
    abort();
}
