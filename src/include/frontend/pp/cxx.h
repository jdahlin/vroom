/*
 * What the C++ front end asks of the preprocessor beyond C (pp.h).  C++
 * only: C's token stream and the lexer pay nothing for it.
 */
#ifndef VCC_FRONTEND_PP_CXX_H
#define VCC_FRONTEND_PP_CXX_H

#include "frontend/pp/pp.h"

namespace pp
{

/* the operators C has not ([lex.operators]) */
enum class CxxPunct : uint8_t { None, Spaceship, PeriodStar, ArrowStar };

struct CxxToken {
    /* kind is a lex::TokenKind; spelling and length cover all of the C++
       token, also when punct or suffix_length say more than kind does */
    pp::Ptok token;
    CxxPunct punct;
    /* a user-defined literal's ud-suffix, the last bytes of the spelling
       ([lex.ext]); 0: none */
    uint32_t suffix_length;
};

/* token_next for C++ ([lex.pptoken]); use one of the two for a whole
   translation unit */
void cxx_token_next(pp::Context *p, pp::CxxToken *t);

} // namespace pp

#endif
