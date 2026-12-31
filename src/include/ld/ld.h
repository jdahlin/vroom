/*
 * vld: our ELF linker for the arm64 kernel build (step 2.8).
 *
 * Takes an ld.lld command line and produces the same output as lld for the
 * links the kernel build does: ld -r (vmlinux.o) and the final link of
 * vmlinux driven by the kernel's linker script.  Inputs are mmap'ed, all
 * heavy phases are parallel, the output is assembled in one buffer and
 * written with a single write.
 *
 * ld_main() is reentrant across calls; it runs one ELF link at a time (it
 * takes a lock), while Mach-O links, whose state is their own, run
 * concurrently.  Relative paths are resolved against
 * dirfd.  Diagnostics go to err.
 */
#ifndef VCC_LD_H
#define VCC_LD_H
#include "port/fd.h"
#include "common/attributes.h"
#include "common/message.h"
#include <stdarg.h>
#include <atomic>
#include <stdbool.h>
#include <stdio.h>

namespace ld
{

struct LinkHost;    /* ld/link-host.h */
struct LinkRequest; /* ld/link-options.h */

/*
 * Where a linker tool's errors and warnings go (ld/diagnostics.cpp): lines of
 * the form "PROGRAM: error: MESSAGE", as lld and llvm's tools write them.
 * The one diagnostics function of vld's ELF and Mach-O links, vobjcopy and
 * vnm; each run has its own.  Written under a process-wide lock, so the
 * threads of one link can report at once.
 */
struct Diagnostics {
    FILE *error_stream;
    const char *program;          /* "vld", "vobjcopy", "vnm" */
    std::atomic<int> error_count; /* errors reported, also past the limit */
    int error_limit;              /* errors printed at most; 0: no limit */
    bool
        limit_is_announced; /* at the limit: "too many errors emitted, stopping now" (lld) */
    bool
        blank_line_after_multiline; /* lld: a blank line after a multi-line diagnostic */
    bool last_was_multiline;
    const LinkHost *host; /* its messages go there; null: to the stream */

    /* a fresh run of PROGRAM writing to STREAM (stderr when null) */
    void reset(FILE *stream, const char *name, int limit)
    {
        error_stream = stream;
        if (!stream)
            error_stream = stderr;
        program = name;
        error_count.store(0, std::memory_order_relaxed);
        error_limit = limit;
        limit_is_announced = false;
        blank_line_after_multiline = false;
        last_was_multiline = false;
        host = nullptr;
    }
};
VFORMAT(3, 0)
void diagnostic_report(ld::Diagnostics *diagnostics, const char *kind,
                       const char *fmt, va_list ap);

/* out: standard output of the link (--version, --print-gc-sections); null: stdout */
int ld_main(int argc, char **argv, port::Dir dirfd, FILE *err,
            FILE *out = nullptr);

/* for vlink's main: this process is a link and nothing else (thread-pool.cpp), and its mappings are left to its end
   (region.cpp) */
extern bool standalone;
extern bool keep_mappings;

/* a global symbol of an object that holds a unit (ld/link-units.cpp) */
struct LinkUnitSymbol {
    const char *name;
    bool is_defined; /* here */
    bool is_kept;    /* ... and this is the definition the program gets */
    /* an object of the link defines it, and nothing can take its place at run time: code need not
       ask the dynamic linker where it is */
    bool is_in_image;
};

/* a unit among a link's inputs: v++ -c -flto's section of it */
struct LinkUnit {
    const char *path; /* for diagnostics */
    const uint8_t *bytes;
    size_t size;
    const LinkUnitSymbol *symbols;
    uint32_t symbol_count;
    /* what the compiler makes of it: a native object, malloc'ed */
    uint8_t *object;
    size_t object_size;
    bool
        is_taken_from; /* ... with functions of this one in others, which may name what is here: it stays in the
                           link though nothing else may */
};

/* the compiler for a link's units; false: an error, which `messages` was given */
using UnitsCompile = bool(void *context, ld::LinkUnit *units, uint32_t count,
                          const common::MessageSink &messages);
struct UnitsCompiler {
    UnitsCompile *compile = nullptr; /* null: such an object is an error */
    void *context = nullptr;
};
/* ... of ld_main's links, set by a program that has one; link's has it in its host (ld/link-host.h) */
extern UnitsCompiler units_compiler;

/* One link for a caller inside the process, by the linker of the options' format
   (ld/link-options.h).  `out` as ld_main's, only what an
   option lists (garbage_listed) is written there */
int link(const LinkRequest &request, port::Dir dirfd, FILE *out,
         const LinkHost &host);

/* arm64 Mach-O executables from MH_OBJECTs (platform/darwin/macho-linker.cpp);
   ld_main dispatches here when the first input is Mach-O */
int macho_link(int argc, char **argv, port::Dir dirfd, FILE *err);
int macho_link(const LinkRequest &request, port::Dir dirfd,
               const LinkHost &host);

/* x86-64 PE32+ executables and DLLs from COFF objects (platform/win/pe-linker.cpp);
   ld_main dispatches here when the first input is COFF x86-64 or -m i386pep is given */
int pe_link(int argc, char **argv, port::Dir dirfd, FILE *err);
int pe_link(const LinkRequest &request, port::Dir dirfd, const LinkHost &host);
} // namespace ld
#include <stdbool.h>
namespace ld
{
bool pe_link_wanted(int argc, char **argv, port::Dir dirfd);

/* WebAssembly modules from wasm objects, wasm-ld's command line
   (platform/wasm/wasm-linker.cpp); ld_main dispatches here when argv[0] names
   wasm-ld, -m wasm32 or -m wasm64 is given, or the first input is a wasm
   object */
int wasm_link(int argc, char **argv, port::Dir dirfd, FILE *err);
int wasm_link(const LinkRequest &request, port::Dir dirfd,
              const LinkHost &host);
bool wasm_link_wanted(int argc, char **argv, port::Dir dirfd);
int wasm_ld_main(int argc, char **argv);

/* objcopy/nm subset used by the kernel build (objcopy.c) */
int objcopy_main(int argc, char **argv, port::Dir dirfd, FILE *err);
int nm_main(int argc, char **argv, port::Dir dirfd, FILE *out, FILE *err);

} // namespace ld
#endif
