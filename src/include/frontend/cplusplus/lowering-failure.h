#ifndef VCC_FRONTEND_CPLUSPLUS_LOWERING_FAILURE_H
#define VCC_FRONTEND_CPLUSPLUS_LOWERING_FAILURE_H
/*
 * lowering-failure.h: why a translation unit was not emitted (shared by the
 * C type table in emit/ and the lowering).
 */
#include <array>

#include "frontend/cplusplus/c-front-end.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/* why a translation unit was not lowered: the first construct lowering has
   no rule for, at a token ("" if none: the unit was lowered) */
struct LoweringFailure {
    const char *what = "";
    TokenIndex at;
    /* a declaration the analysis does not support: the subclause whose
       rules are missing (unsupported_construct), at its first token, ""
       if none */
    const char *subclause = "";
    /* ... and the check in vcc that refused it (unsupported_construct) */
    const char *file = "";
    uint32_t line = 0;
    const char *function = "";
    /* ... and the construct's form, when the subclause alone is too general
       (unsupported_construct::detail), "" if none */
    const char *detail = "";
    /* a refusal because a declaration not analysed holds a name
       (unsupported_construct::holder): what that declaration was refused
       for, the root cause; cause_subclause "" if none */
    TokenIndex cause_at;
    const char *cause_subclause = "", *cause_detail = "";
    const char *cause_file = "";
    uint32_t cause_line = 0;
    /* a declaration kept as tokens: where the parse stopped and what it
       expected there (parser::unparsed_reason), at 0 if not known; ""
       if none */
    TokenIndex parse_at;
    const char *expected = "", *parse_subclause = "";
    bool later_step = false;
    /* the analysis's (analysis_complete), not code generation's */
    bool front_end = false;
    /* an entity lowering needs but cannot name: what it is and why
       (symbol_refusal), "" if none; and where it is declared, 0 if not
       known */
    std::array<char, 512> entity_text = {};
    TokenIndex entity_at;
};

} // namespace cplusplus

#endif
