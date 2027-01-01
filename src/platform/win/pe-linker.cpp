/*
 * vlink for Windows x64 (MinGW-w64): COFF x86-64 objects, archives and
 * import libraries -> a PE32+ executable or DLL.  ld_main() hands a link
 * here when its first input is a COFF x86-64 object or the command line has
 * -m i386pep (doc/PLAN-win64.md, step WIN7).
 *
 * The command line is GNU ld's as clang --target=x86_64-w64-mingw32 passes
 * it to ld.lld, and the output is meant to be byte-identical to ld.lld's
 * (lld-link in MinGW mode) for the same command line, so lld's observable
 * choices are reproduced: the order in which input files and archive
 * members are read (a FIFO of load tasks), chunk order (non-COMDAT sections
 * by index, then COMDAT leaders and COMMONs in symbol order, then
 * associative sections), partial sections sorted by full name and merged
 * into output sections (.idata/.xdata/.CRT/.ctors/.dtors/.00cfg into
 * .rdata, .bss into .data), the synthetic import tables and thunks, MinGW's
 * __CTOR_LIST__/__DTOR_LIST__ and runtime pseudo relocations, base
 * relocation blocks, sorted .pdata, the .buildid debug directory with an
 * XXH3-based build id, and the COFF symbol table lld writes for MinGW.
 *
 * One TU like ld.c: the files below are #included in order.
 *   pe-options.c    command line (lld's MinGW driver), library search
 *   pe-request.c    the library's request, in place of a command line
 *   pe-input.c      objects, archives, short import records, symbols
 *   pe-resolve.c    load queue, directives, the driver's resolution steps,
 *                   undefined symbols, --gc-sections
 *   pe-export.c     exports (.edata), MinGW auto-export, --out-implib
 *   pe-layout.c     partial/output sections, synthetic chunks, addresses
 *   pe-write.c      relocations, headers, symbol table, build id, -Map
 */
#include <algorithm>
#include <bit>
#include <array>
#include "common/attributes.h"
#include "common/block-arena.h"
#include "port/fd.h"
#include "common/literal.h"
#include "ld/ld.h"
#include "ld/link-host.h"
#include "ld/link-options.h"
#include "common/digest.h"
#include "common/hash-table.h"
#include "common/leb128.h"
#include "common/string-table.h"
#include "common/vector.h"
#include "port/task.h"

#include "pe-linker-internal.h"

#include <ctype.h>
#include <errno.h>
#include "port/sync.h"
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

namespace ld
{

/* ---------------- state of the one link that runs at a time ---------------- */

static ld::PeConfig cfg;
static FILE *pe_err_stream;
static const char *pe_prog = "vlink";
static int pe_error_count, pe_warning_count;
static port::Dir pe_dirfd = port::CURRENT_DIR;
static const LinkHost *pe_host; /* null for vlink */

static common::vector<ld::PeFile *> pe_objects; /* lld's objFileInstances */
static common::vector<ld::PeFile *> pe_imports; /* lld's importFileInstances */
static common::vector<ld::PeSymbol *>
    pe_globals;                           /* every global, in insertion order */
static common::HashIndex pe_global_index; /* of pe_globals, by name */
static uint32_t pe_chunk_order;

/* ---------------- memory: one arena per link ---------------- */

static common::BlockArena<size_t{1} << 20> pe_memory;

static char *pe_strndup(const char *s, size_t n)
{
    char *p = static_cast<char *>(pe_memory.allocate_zeroed(n + 1));
    memcpy(p, s, n);
    p[n] = 0;
    return p;
}

static char *pe_strdup(const char *s)
{
    return pe_strndup(s, strlen(s));
}

static char *pe_format(const char *fmt, ...) VFORMAT(1, 2);
static char *pe_format(const char *fmt, ...)
{
    va_list ap{}, aq{};
    va_start(ap, fmt);
    va_copy(aq, ap);
    int n = vsnprintf(nullptr, 0, fmt, ap);
    va_end(ap);
    char *p = static_cast<char *>(
        pe_memory.allocate_zeroed(static_cast<size_t>(n) + 1));
    vsnprintf(p, static_cast<size_t>(n) + 1, fmt, aq);
    va_end(aq);
    return p;
}

/* ---------------- diagnostics ---------------- */

static VFORMAT(2, 0) void pe_say(common::MessageLevel level, const char *fmt,
                                 va_list ap)
{
    if (message_say(pe_host, level, fmt, ap))
        return;
    fprintf(pe_err_stream, "%s: %s: ", pe_prog,
            level == common::MessageLevel::Error ? "error" : "warning");
    vfprintf(pe_err_stream, fmt, ap);
    fputc('\n', pe_err_stream);
}

static void pe_error(const char *fmt, ...) VFORMAT(1, 2);
static void pe_error(const char *fmt, ...)
{
    va_list ap{};
    va_start(ap, fmt);
    if (pe_error_count++ < 20) {
        pe_say(common::MessageLevel::Error, fmt, ap);
    } else if (pe_error_count == 21) {
        static constexpr const char *text =
            "too many errors emitted, stopping now";
        if (pe_host)
            pe_host->messages->take(pe_host->messages->context, {.text = text});
        else
            fprintf(pe_err_stream, "%s: error: %s\n", pe_prog, text);
    }
    va_end(ap);
}

static void pe_warn(const char *fmt, ...) VFORMAT(1, 2);
static void pe_warn(const char *fmt, ...)
{
    va_list ap{};
    va_start(ap, fmt);
    if (cfg.fatal_warnings)
        pe_error_count++;
    pe_say(cfg.fatal_warnings ? common::MessageLevel::Error
                              : common::MessageLevel::Warning,
           fmt, ap);
    pe_warning_count++;
    va_end(ap);
}

static void pe_log(const char *fmt, ...) VFORMAT(1, 2);
static void pe_log(const char *fmt, ...)
{
    if (!cfg.verbose)
        return;
    va_list ap{};
    va_start(ap, fmt);
    fprintf(pe_err_stream, "%s: ", pe_prog);
    vfprintf(pe_err_stream, fmt, ap);
    fputc('\n', pe_err_stream);
    va_end(ap);
}

static const char *pe_basename(const char *p)
{
    const char *s = strrchr(p, '/');
    if (s) {
        return s + 1;
    }
    return p;
}

/* lld's toString(InputFile): "archive.a(member.o)" or the path */
static const char *pe_file_name(const ld::PeFile *f)
{
    if (!f)
        return "<internal>";
    if (!f->parent)
        return f->path;
    return pe_format("%s(%s)", pe_basename(f->parent), pe_basename(f->path));
}

} // namespace ld
#include "pe-options.cpp"
#include "pe-options-msvc.cpp"
#include "pe-request.cpp"
namespace ld
{
} // namespace ld
#include "pe-input.cpp"
namespace ld
{
} // namespace ld
#include "pe-resolve.cpp"
namespace ld
{
} // namespace ld
#include "pe-export.cpp"
namespace ld
{
} // namespace ld
#include "pe-layout.cpp"
namespace ld
{
} // namespace ld
#include "pe-write.cpp"
namespace ld
{

/* ---------------- entry ---------------- */

static void pe_state_reset()
{
    for (auto &pe_object : pe_objects)
        pe_object->chunks.release();
    cfg.exports.release();
    cfg.align_comm.release();
    cfg.alternate_names.release();
    cfg.merges.release();
    cfg.includes.release();
    cfg.optional_includes.release();
    cfg.exclude_libs.release();
    cfg.exclude_symbols.release();
    pe_objects.release();
    pe_imports.release();
    pe_globals.release();
    pe_global_index.release();
    pe_chunk_order = 0;
    pe_error_count = pe_warning_count = 0;
    pe_input_reset();
    pe_resolve_reset();
    pe_layout_reset();
    pe_write_reset();
    pe_memory.release();
    cfg = {};
}

static int pe_passes_run()
{
    if (pe_error_count)
        return 1;
    pe_symbols_init();
    if (!pe_resolve_run() || pe_error_count)
        return 1;
    if (!pe_layout_run() || pe_error_count)
        return 1;
    if (!pe_write_run() || pe_error_count)
        return 1;
    return 0;
}

/* one PE link at a time in the process, and the state it leaves */
static port::Mutex pe_link_lock = PORT_MUTEX_INIT;

struct PeLinkScope {
    PeLinkScope(port::Dir dirfd, FILE *err, const LinkHost *host)
    {
        port::task_mutex_lock(&pe_link_lock);
        pe_host = host;
        pe_err_stream = err ? err : stderr;
        pe_dirfd = dirfd;
        pe_prog = "vlink";
    }
    ~PeLinkScope()
    {
        pe_state_reset();
        pe_host = nullptr;
        port::mutex_unlock(&pe_link_lock);
    }
    PeLinkScope(const PeLinkScope &) = delete;
    PeLinkScope &operator=(const PeLinkScope &) = delete;
};

int pe_link(int argc, char **argv, port::Dir dirfd, FILE *err)
{
    const PeLinkScope scope(dirfd, err, nullptr);
    if (argc > 0)
        pe_prog = pe_basename(argv[0]);
    if (!pe_options_parse(argc, argv)) /* (--version, --help) */
        return pe_error_count != 0;
    return pe_passes_run();
}

int pe_link(const LinkRequest &request, port::Dir dirfd, const LinkHost &host)
{
    const PeLinkScope scope(dirfd, nullptr, &host);
    pe_request_apply(request);
    return pe_passes_run();
}

/* the first input is a COFF object for x64 or arm64, or -m i386pep or arm64pe is given */
bool pe_link_wanted(int argc, char **argv, port::Dir dirfd)
{
    if (pe_msvc_style(argc, argv))
        return true;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (!strcmp(a, "-m") && i + 1 < argc)
            return !strcmp(argv[i + 1], "i386pep") ||
                   !strcmp(argv[i + 1], "arm64pe");
        if (!strcmp(a, "-mi386pep") || !strcmp(a, "-marm64pe"))
            return true;
    }
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (a[0] == '-') {
            if (!strcmp(a, "-o") || !strcmp(a, "-T") || !strcmp(a, "-L") ||
                !strcmp(a, "-l") || !strcmp(a, "-e") || !strcmp(a, "-u") ||
                !strcmp(a, "-m") || !strcmp(a, "-Map") || !strcmp(a, "-z") ||
                !strcmp(a, "--sysroot") || !strcmp(a, "-arch") ||
                !strcmp(a, "-syslibroot"))
                i++;
            continue;
        }
        int fd = port::file_open_read_at(dirfd, a);
        if (fd < 0)
            return false;
        std::array<uint8_t, 4> m{};
        bool r =
            port::file_read_bytes(fd, m.data(), 4) == 4 &&
            ((m[0] == 0x64 && m[1] == 0x86) || (m[0] == 0x64 && m[1] == 0xaa));
        port::file_close(fd);
        return r;
    }
    return false;
}

} // namespace ld
