/*
 * link.h: what a link is asked for, in the library's own terms.
 *
 * Purpose: options.h's counterpart for the linker.  The vocabulary is the
 * linkers' own (ld/link-options.h), so that nothing is said twice; a compiler's
 * command adds what the link takes from its toolchain.
 * Boundary: no spelling of an option.
 * Lifetime: plain values; strings and spans belong to the Invocation or Plan
 * that holds them.
 */
#ifndef VCC_VROOM_LINK_H
#define VCC_VROOM_LINK_H

#include "ld/link-options.h"

namespace vroom
{

using ld::ElfLinkOptions;
using ld::LinkFormat;
using ld::LinkInput;
using ld::LinkInputKind;
using ld::LinkOptions;
using ld::LinkOutput;
using ld::LocalSymbols;
using ld::MachLinkOptions;
using ld::OrphanSections;
using ld::PeLinkOptions;
using ld::Stripped;
using ld::SymbolHash;
using ld::SymbolicBinding;
using ld::WasmLinkOptions;
using ld::WasmUndefined;

/* What a link takes from the toolchain besides its own inputs */
struct RuntimeUse {
    bool startup_files = true;
    bool default_libraries = true;
    bool is_cxx = false;     /* the C++ library and what it needs */
    bool cxx_library = true; /* false: only what it needs */
    bool cxx_library_is_static = false;
    bool compiler_runtime_is_static = false;
    bool threads = false;
    bool is_reactor = false; /* WebAssembly: its functions are called */
    bool wide_entry = false; /* Windows: the program starts at wmain */
};

} // namespace vroom
#endif
