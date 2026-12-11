/*
 * library-builtins.cpp: [ext:gnu_library_builtins] GCC's __builtin_ forms
 * of ISO C library functions (GCC manual 6.63, Other Built-in Functions
 * Provided by GCC: "GCC includes built-in versions of many of the
 * functions in the standard C library.  These functions come in two
 * forms: one whose names start with the __builtin_ prefix, and the other
 * without.  Both forms have the same type (including prototype), the same
 * address (when their address is taken), and the same meaning as the C
 * library functions").  clang declares one implicitly at its first use,
 * with its C library prototype, and calls the library function where it
 * does not expand it; so does analysis: an unqualified name lookup finds
 * nothing for __builtin_NAME, NAME in the table below, and the function
 * is declared in the global namespace with C language linkage ([dcl.link])
 * under the library's name, which is its symbol.
 */
#include "../../../cplusplus-internal.h"
#include "frontend/cplusplus/c-headers.h"
#include "frontend/cplusplus/c-builtin-fold.h"
#include "frontend/cplusplus/c-front-end.h"
#include "frontend/cplusplus/builtin-registry.h"
#include <limits>

namespace cplusplus
{

/* [ext:clang_builtin_functions] clang's builtin functions that are not C
   library functions (__builtin_coro_resume, __builtin_launder, ...) all
   have names starting with __builtin_, which [lex.name]/3 reserves: no
   program declares a type with one, so an unqualified one is a function's
   name, and `__builtin_coro_resume(h);` is an expression statement
   ([stmt.ambig]/1) and not a declaration of h */
static bool names_clang_builtin_function(const char *spelling, size_t length)
{
    static constexpr char prefix[] = "__builtin_";
    return length > sizeof prefix - 1 &&
           !memcmp(spelling, prefix, sizeof prefix - 1);
}

/* name is a builtin of vcc's C front end, which clang declares at its
   first use (a function's name to the parser), or any other clang builtin
   function */
bool Parser::names_compiler_builtin(uint32_t name)
{
    size_t length = 0;
    /* the identifier's number is the preprocessor's plus one */
    const char *spelling = tokens.pp.identifier_spelling(name - 1, &length);
    if (cc::ast_builder_builtin_signature(spelling, length) != nullptr)
        return true;
    return names_clang_builtin_function(spelling, length);
}

} // namespace cplusplus
