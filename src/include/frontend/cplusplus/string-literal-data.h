#ifndef VCC_CPLUSPLUS_STRING_LITERAL_DATA_H
#define VCC_CPLUSPLUS_STRING_LITERAL_DATA_H

/*
 * The bytes of a string literal or a predefined name ([lex.string],
 * [dcl.fct.def.general]/8): the code units little-endian, the terminator
 * included, from the analysis alone (doc/PLAN-cxx-emit.md U3).
 */

#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

struct StringLiteralData {
    OwnedArray<uint8_t> bytes;
    /* code units, with the terminator */
    uint32_t count = 0;
    /* bytes per code unit: 1, 2 or 4 */
    uint8_t size = 1;
    /* the lexer's token kind of the literal's prefix (lex::LexToken*) */
    uint8_t kind = 0;
};

/* the string-literal node n */
void string_literal_data(const SemanticAnalysis &analysis,
                         const SemanticNode &n, StringLiteralData &out);

/* the predefined-name node n (__func__ and kin) */
void predefined_name_data(const SemanticAnalysis &analysis,
                          const SemanticNode &n, StringLiteralData &out);

} // namespace cplusplus

#endif
