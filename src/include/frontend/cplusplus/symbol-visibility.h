#ifndef VCC_CPLUSPLUS_SYMBOL_VISIBILITY_H
#define VCC_CPLUSPLUS_SYMBOL_VISIBILITY_H

/*
 * [impl.clang] The ELF visibility of the symbol of an entity or a class,
 * from the analysis alone (doc/PLAN-cxx-emit.md U2b): its visibility
 * attribute, its class's and namespace's, -fvisibility-inlines-hidden, its
 * template arguments'.  none: nothing decides, the symbol keeps the
 * default.
 */

#include "frontend/cplusplus/optional.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

enum class SymbolVisibility : uint8_t { Default, Protected, Hidden };

class VisibilityRules
{
  public:
    /* inlines_hidden: -fvisibility-inlines-hidden; default_visibility:
       -fvisibility='s STV_* */
    VisibilityRules(const SemanticAnalysis &analysis, bool inlines_hidden,
                    int default_visibility)
        : analysis(analysis), inlines_hidden(inlines_hidden),
          default_visibility(default_visibility)
    {
    }
    Optional<SymbolVisibility> of_entity(EntityIndex e) const;
    Optional<SymbolVisibility> of_class(TypeIndex t) const;

  private:
    static SymbolVisibility named(int stv);
    /* what a visibility attribute of k, or #pragma GCC visibility where it
       is declared, says; -1: neither */
    int own_visibility(EntityIndex k) const;
    int pragma_visibility(EntityIndex k) const;
    /* what a visibility attribute of k, or of the nearest class (when
       classes) or namespace around it, says; -1: none */
    int attributed_visibility(EntityIndex k, bool classes) const;
    /* a type's: its class's or enumeration's (attributed, else the
       default), restricted by its template arguments'; a pointer's,
       reference's or array's is its operand's */
    int type_visibility(QualifiedType t, uint32_t depth) const;
    /* the most restrictive of the type arguments of specialization k's */
    int arguments_visibility(EntityIndex k, uint32_t depth) const;

    const SemanticAnalysis &analysis;
    bool inlines_hidden;
    int default_visibility;
};

} // namespace cplusplus

#endif
