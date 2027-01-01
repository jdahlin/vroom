/*
 * header-boundary.h: a C++ compile that stops behind its -include files.
 *
 * Purpose: what those files declare is analysed once, and many units go on
 * from there: the caller forks its process at the stop, and each child names
 * another source and other outputs (doc/PLAN-header-sharing.md).
 * Boundary: the stop alone.  Which compiles may share, and whether the files
 * still are what was read, is the caller's to know.  What a compile gives is
 * that of the same job without a stop, or `missed` says that it is not.
 * Threads: a compile with a stop starts none of its own before it, but the
 * lexer's reading ahead (lex::file_prefetch_set) is the process's.
 */
#ifndef VCC_VROOM_HEADER_BOUNDARY_H
#define VCC_VROOM_HEADER_BOUNDARY_H

#include <setjmp.h>
#include <string_view>

#include "common/span.h"
#include "vroom/diagnostic.h"

namespace cplusplus
{
struct PrefixWatch;
} // namespace cplusplus

namespace vroom
{

/* what the unit is, as the job's fields of these names.  The strings last as
   long as the compile */
struct BoundaryNames {
    std::string_view source, output, depfile;
    common::VspanRange<const std::string_view> depfile_targets;
};

/* the compile, where it stopped */
struct BoundaryStop {
    /* it ended before the stop, or is of a kind that has none: `diagnostics`
       may say why, and there is nothing to go on with */
    bool has_ended = false;
    const Diagnostics &diagnostics; /* so far */
    /* the -include files, as the #include and #define lines that were read */
    std::string_view includes;
    /* the files read, and the paths where none was found */
    common::VspanRange<const char *const> read, absent;
    /* to be set: lines of #define and #undef, run before the source; or null.
       Lasts as long as the compile */
    const char *definitions = nullptr;
};

struct HeaderBoundary {
    void *context = nullptr;
    /* called once in a compile, on its thread */
    void (*reached)(void *context, HeaderBoundary &boundary,
                    BoundaryStop &stop) = nullptr;
    /* lines read behind the -include files: the module- and
       import-declarations that every source which goes on from here begins
       with; or empty */
    std::string_view first_lines;
    /* the -include files are not the command's, and the unit may not include
       them: takes what it reaches of them (frontend/cplusplus/prefix-fact.h) */
    cplusplus::PrefixWatch *watch = nullptr;

    /* the job's at the call, which may set others */
    BoundaryNames names;
    /* set at the call, in a process that did not begin the compile: where a
       fatal error leaves for.  The compile's own exits are another's */
    jmp_buf *exit = nullptr;
    /* the result is not that of the job without a stop: to be compiled so */
    bool missed = false;
};

} // namespace vroom
#endif
