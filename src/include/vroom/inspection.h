/*
 * inspection.h: what vroom's own developers ask a compile to show or check.
 *
 * Purpose: one place for the aids of tests and measurements, so that no other
 * option struct has any.
 * Boundary: nothing a user of the compiler needs.  All off by default, and
 * nothing here is promised to stay.  What each output holds is its component's
 * to say (frontend/cplusplus/dump/, codegen/vir/).  Aids for a whole session
 * that change no result are SessionOptions::developer.
 */
#ifndef VCC_VROOM_INSPECTION_H
#define VCC_VROOM_INSPECTION_H

#include <optional>
#include <stdint.h>
#include <string_view>

namespace vroom
{

/* the preprocessor's tokens */
struct TokenInspection {
    std::string_view compared; /* a file of tokens that they must equal */
    bool hashed = false;
    bool counted = false;

    bool operator==(const TokenInspection &) const = default;
};

/* the C++ front end */
struct CxxInspection {
    std::string_view outputs;              /* names of its outputs, by commas */
    bool only_lexical_diagnostics = false; /* none of the analysis */
    bool parser_fallbacks = false; /* where a declaration stayed tokens */
    bool statistics = false;
    bool notes = false;
    bool released_syntax_checked = false;      /* reading it again is a fault */
    std::optional<uint32_t> speculation_limit; /* the parser's tries */

    bool operator==(const CxxInspection &) const = default;
};

/* which pairs of compares become one conditional compare */
enum class CompareMerging : uint8_t { Select, All, None };
/* who makes C's functions (doc/PLAN-c-lowering.md) */
enum class CFunctionMaker : uint8_t { Walker, Library, Alternate };

/* the code generator's intermediate form.  Only `passes`, `compares`,
   `probes` and `pass_limit` change the code */
struct VirInspection {
    bool verified = false;
    bool reread = false; /* code is made from the unit's bytes, read back */
    /* empty: as the build decides (VCC_CHECK_ALLOCATION) */
    std::optional<bool> allocation_checked;
    bool allocation_refused = false;   /* the check fails, for a test */
    bool landing_pads_refused = false; /* by the lowering, for a test */
    bool dumped = false;               /* before and after the passes */
    std::string_view dumped_after;     /* PASS[@FUNCTION] */
    bool stops_after_dump = false;
    bool functions_reported = false;
    bool loops_reported = false; /* what the vectorizer made of them */
    bool statistics = false;
    std::string_view passes; /* which run, and which are timed or checked */
    /* passes change the first so many things of a function */
    std::optional<uint32_t> pass_limit;
    std::string_view limited_function; /* empty: every one */
    bool limited_things_listed = false;
    CompareMerging compares = CompareMerging::Select;
    CFunctionMaker c_functions = CFunctionMaker::Library;
    uint16_t probes = 0; /* a nop after each allocator edit of these kinds */
    bool edits_mapped = false;
    std::string_view mapped_function; /* empty: every one */

    bool operator==(const VirInspection &) const = default;
};

struct InspectionOptions {
    TokenInspection tokens;
    CxxInspection cxx;
    VirInspection vir;
    bool style_checked = false;        /* the names and style of the source */
    bool layouts_listed = false;       /* checks of each record's layout */
    std::string_view failing_function; /* its walk runs out of memory */

    bool operator==(const InspectionOptions &) const = default;
};

} // namespace vroom
#endif
