/* symbol-attributes.cpp: what an entity's attributes ask of its symbol, from the analysis alone (symbol-attributes.h) */
#include "frontend/cplusplus/symbol-attributes.h"

namespace cplusplus
{

SymbolAttributes symbol_attributes_of(const SemanticAnalysis &analysis,
                                      EntityIndex e)
{
    const Entity &x = analysis.entity_table[e];
    SymbolAttributes out;
    out.noinline = x.gnu_flags.has(GnuFlag::Noinline);
    out.always_inline = x.gnu_flags.has(GnuFlag::AlwaysInline);
    out.nodebug = x.gnu_flags.has(GnuFlag::Nodebug);
    out.noreturn = x.gnu_flags.has(GnuFlag::Noreturn);
    /* [except.spec]/1-2: no exception leaves a non-throwing function (one
       that reaches it there calls std::terminate, [except.terminate]/1):
       its calls need no landing pad, as clang's nounwind */
    out.nothrow = x.kind == Entity::Kind::Function &&
                  analysis.type_table[x.type.unqualified()].non_throwing;
    /* a weak definition may be replaced at link time, an inline one too:
       a call to it stays a call, as clang's */
    if (x.gnu_flags.has(GnuFlag::Weak) ||
        (x.gnu_flags.has(GnuFlag::WeakImport) && !x.defined)) {
        out.weak = true;
        out.noinline = true;
    }
    /* selectany: one of the copies the linker finds is kept */
    if (x.gnu_flags.has(GnuFlag::Selectany))
        out.weak = true;
    /* an inline gnu_inline function: C's GNU extern inline, which the
       code generator inlines and never emits */
    out.gnu_inline = x.gnu_flags.has(GnuFlag::InlineDefinition) && x.inline_;
    if (x.gnu_flags.has(GnuFlag::PreserveAll))
        out.preserve = PreserveRegisters::All;
    else if (x.gnu_flags.has(GnuFlag::PreserveMost))
        out.preserve = PreserveRegisters::Most;
    if (x.gnu_flags.has(GnuFlag::Used))
        out.keep = true;
    /* [depr.static.constexpr]/1 [impl.clang]: the redundant redeclaration of
       an inline member at namespace scope is a definition clang emits
       whether used or not, internal in an unnamed namespace */
    if (x.kind == Entity::Kind::Variable &&
        x.linkage_of_name == Entity::Linkage::Internal)
        for (EntityIndex member : analysis.weak_static_members)
            if (member == e)
                out.keep = true;
    /* [ext:gnu_attributes] constructor and destructor: an entry of the
       program's .init_array or .fini_array, ordered by the priority, where
       the function is defined; it is emitted though nothing refers to it */
    if ((x.gnu_flags & (GnuFlag::Constructor | GnuFlag::Destructor)) &&
        x.defined) {
        out.constructor = x.gnu_flags.has(GnuFlag::Constructor);
        out.destructor = !out.constructor;
        out.priority = x.details().gnu_priority;
        out.keep = true;
    }
    if (x.gnu_flags.has(GnuFlag::Cleanup))
        out.cleanup = x.details().gnu_cleanup;
    out.section = x.details().section;
    if (x.kind == Entity::Kind::Variable)
        out.alignment = x.details().alignment;
    return out;
}

} // namespace cplusplus
