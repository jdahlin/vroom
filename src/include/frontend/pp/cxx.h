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
    /* an identifier that touches the literal and is no ud-suffix of it */
    bool reserved_suffix;
    /* where the outermost macro that made the token was invoked, 0: none
       (loc is then the token's own place; for a macro's body token, the same) */
    uint32_t expansion;
    /* ... and where the invocation ends */
    uint32_t expansion_end;
};

/* [lex.pptoken]/1: the module-keyword or import-keyword phase 4 made of an
   identifier that starts a directive ([cpp.module]/3, [cpp.import]/4) */
enum class CxxDirectiveKeyword : uint8_t { None, Module, Import };
CxxDirectiveKeyword cxx_directive_keyword(const pp::CxxToken &t);

/* token_next for C++ ([lex.pptoken]); use one of the two for a whole
   translation unit */
void cxx_token_next(pp::Context *p, pp::CxxToken *t);

/* A token as it stands in a file: a name that is no macro's, a number or a
   punctuator, all of whose characters are its own. */
struct CxxFileToken {
    const lex::Token *token; /* null: the next token may be something else */
    const char *spelling;    /* (16 bytes may be read) */
    uint32_t location;
};
/* OPTIMIZATION: most tokens are such, and need none of what cxx_token_next
   looks for.  The next token, not taken yet: looking runs no directive and
   reports nothing */
CxxFileToken cxx_file_token(const pp::Context *p);
/* ... taken, as cxx_token_next would have */
void cxx_file_token_take(pp::Context *p);

/*
 * The text of an imported module unit, as -E printed it: its tokens come next,
 * then an end of file, after which module_text_leave goes on where the import
 * stands.  No identifier in it is a macro's name, and it defines none.  `path`
 * is the module file's, for messages; its line markers name the sources.
 */
void module_text_enter(pp::Context *p, const char *path, const char *text,
                       size_t length);
/* ... the front end's own text, of a system header that is no file */
void builtin_text_enter(pp::Context *p, const char *text, size_t length);
void module_text_leave(pp::Context *p);

/*
 * Where t's characters are written.  t.token.loc is where the token appears,
 * which for one of a macro's body is where the macro was used (a
 * function-like macro: its closing parenthesis, not its name); this is in the
 * macro's definition or argument.  0: nowhere (#x, a##b, __LINE__), or in a
 * definition shared from another translation unit.  Call it before the next
 * token is asked for.
 */
uint32_t cxx_spelling_location(pp::Context *p, const pp::CxxToken *t);

/*
 * t's spelling as [lex.phases]/1 leaves it: without line splices, except
 * inside a raw string's quotes ([lex.pptoken]/3.1).  t->token.s itself when
 * it has none, else built in buf, which must hold t->token.len bytes.  What
 * a literal's value is computed from.
 */
const char *cxx_token_spell(const pp::CxxToken *t, char *buf, size_t *len);

/*
 * A pragma the preprocessor does not run itself comes through
 * cxx_token_next as a token where it stands, also one from _Pragma: the
 * text after "#pragma" and its white space ([cpp.pragma]), macros
 * unexpanded, len bytes; null if t is another token.  Good until the next
 * token is asked for.  What it means is the front end's to keep.
 */
const char *cxx_pragma_text(const pp::CxxToken *t, size_t *len);

} // namespace pp

#endif
