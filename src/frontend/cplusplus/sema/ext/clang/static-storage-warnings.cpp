/*
 * static-storage-warnings.cpp: [impl.clang] clang's
 * -Wglobal-constructors and -Wexit-time-destructors (both off by default):
 * a variable of static storage duration whose initialization is code that
 * runs before main, or whose destructor is registered to run at exit.
 * [basic.start.dynamic], [basic.start.term].
 *
 * [impl.clang] A class with a non-trivial destructor gets only the second
 * ("we already warned about them"); neither is issued for a thread-local
 * variable, a template's variable or one in a template's function
 * (clang: not in a template instantiation), and a block variable's
 * initialization is no global constructor (a guard runs it).  A system
 * header's declarations are not reported.
 */
#include <array>

#include "../../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

void SemanticAnalysis::warn_static_storage(sema::Declared e,
                                           bool dynamic_initialization,
                                           bool destroyed) const
{
    const Entity &x = entity_table[e];
    if (x.c11_thread_local || x.cxx_thread_local || x.instantiation ||
        !x.first_declaration ||
        (!x.enclosing.is_global() && entity_table[x.enclosing].instantiation))
        return;
    bool in_block = declared_of(e).enclosing_function().has_value();
    DiagnosticId id = DiagnosticId::SemaExitTimeDestructor;
    if (!destroyed) {
        if (!dynamic_initialization || in_block)
            return;
        id = DiagnosticId::SemaGlobalConstructor;
    }
    /* where clang puts it: the variable's name, its first occurrence in the
       declaration (the declarator; a later one may be in the initializer) */
    SyntaxElement n = entity_table.declaration(x.first_declaration).node;
    TokenIndex at = n.first_token();
    for (TokenIndex t = n.first_token(); t < n.end_token();
         t = TokenIndex{t.index() + 1})
        if (x.name && tokens.identifier(t) == x.name) {
            at = t;
            break;
        }
    std::array<DiagnosticId, 2> reported = {id, id};
    size_t count = 1;
    if (destroyed && !in_block) {
        /* ... and the global destructor, in -Wglobal-constructors */
        reported[1] = DiagnosticId::SemaGlobalDestructor;
        count = 2;
    }
    for (size_t i = 0; i < count; i++) {
        DiagnosticSeverity severity =
            diagnostics.severity_at_token(reported[i], at.index());
        if (!diagnostics.system_header_suppressed(reported[i],
                                                  tokens.location(at)))
            (void)diagnostics.issue_as(reported[i], tokens.location(at),
                                       severity);
    }
}

} // namespace cplusplus
