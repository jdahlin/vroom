/*
 * deleted-definition.cpp: [dcl.fct.def.delete] Deleted definitions.
 *
 * [dcl.fct.def.delete]/1: "A function definition whose function-body is of
 * the form = delete ; is called a deleted definition.  A function with a
 * deleted definition is also called a deleted function."  /2: "A program
 * that refers to a deleted function implicitly or explicitly, other than to
 * declare it, is ill-formed.  [Note 1: ... If a function is overloaded, it
 * is referenced only if the function is selected by overload resolution.
 * ...]"  /4: "A deleted function is implicitly an inline function
 * ([dcl.inline]). ... A deleted definition of a function shall be the
 * first declaration of the function".
 *
 * The parser's function-body is = delete ; (and P2573's = delete (
 * string-literal ) ;, whose message analysis does not keep).
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

bool SemanticAnalysis::deleted_body(SyntaxElement body) const
{
    return explicit_body(body, StandardKeyword::Delete);
}

/* the function-body = delete ... ; or = default ; (keyword k) */
bool SemanticAnalysis::explicit_body(SyntaxElement body,
                                     StandardKeyword k) const
{
    if (body.is_token() || !body || !body.is(SyntaxKind::FunctionBody) ||
        body.size() < 3)
        return false;
    return first_element(body.elements()).is(PreprocessingOpOrPunc::Equal) &&
           first_element(body.elements(1)).is_token() &&
           first_element(body.elements(1)).keyword() == k;
}

AnalysisResult SemanticAnalysis::deleted_definition(SyntaxRef n,
                                                    sema::Function f)
{
    Entity &x = entity_table[f];
    if (x.first_declaration != x.last_declaration)
        /* /4 */
        return ill_formed(n,
                          "a deleted definition of a function shall be the "
                          "first declaration of the function",
                          "dcl.fct.def.delete");
    x.deleted = true;
    x.inline_ = true;
    return AnalysisResult::WellFormed;
}

/* clang: "'f' is unavailable" for a use of an entity declared with the
   unavailable attribute, except where the use is in an unavailable function
   (the diagnostic is delayed there, as a deprecated one is) */
AnalysisResult SemanticAnalysis::unavailable_use(TokenIndex at,
                                                 sema::Declared e)
{
    if (!entity_table[e].gnu_flags.has(GnuFlag::Unavailable))
        return AnalysisResult::WellFormed;
    /* clang delays the diagnostic in an unavailable function, and in a member
       of an unavailable class; a default argument is analysed before the
       function's attributes are all known */
    if (default_argument_function)
        return not_supported_because(
            current_declaration, "ext.gnu",
            "a use of an unavailable function in a default argument");
    /* ... and in the initializer of an unavailable variable */
    /* (not in a lambda body in it: that has a function state of its own) */
    if (initializing_variable && !function_state.active &&
        entity_table[initializing_variable].gnu_flags.has(GnuFlag::Unavailable))
        return AnalysisResult::WellFormed;
    if (function_state.active && function_state.function) {
        sema::Declared c = function_state.function.value();
        while (true) {
            if (entity_table[c].gnu_flags.has(GnuFlag::Unavailable))
                return AnalysisResult::WellFormed;
            const sema::Scope up = c.enclosing();
            if (up.is_global())
                break;
            c = up.declared();
        }
    }
    return ill_formed_at_token(at, "the entity is declared unavailable",
                               "ext.gnu");
}

AnalysisResult SemanticAnalysis::deleted_use(TokenIndex at, sema::Function f)
{
    VTRY(u, unavailable_use(at, f));
    if (!as_function(f) || !function_of(f).deleted_as_declared())
        return AnalysisResult::WellFormed;
    /* /2 */
    deleted_references++;
    deleted_reference_at = at;
    return ill_formed_at_token(at,
                               "a program that refers to a deleted "
                               "function, other than to declare it, is "
                               "ill-formed",
                               "dcl.fct.def.delete");
}

} // namespace cplusplus
