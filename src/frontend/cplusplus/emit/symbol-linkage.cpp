/* symbol-linkage.cpp: the linkage of an entity's symbol, from the analysis alone (symbol-linkage.h) */
#include "frontend/cplusplus/symbol-linkage.h"

namespace cplusplus
{

bool type_without_linkage(QualifiedType t)
{
    const SemanticAnalysis &analysis = sema::current_analysis();
    for (;;) {
        const Type &r = analysis.type_table[t.unqualified()];
        switch (r.kind) {
        case Type::Kind::ClassType: {
            const Entity &x = analysis.entity_table[r.entity];
            /* (an unnamed member class of a class with linkage has its
               class's, class_specifier) */
            return !x.name && !x.details().linkage_name &&
                   x.linkage_of_name != Entity::Linkage::External &&
                   !analysis.declared_of(r.entity).visible_local_class();
        }
        case Type::Kind::Pointer:
        case Type::Kind::LvalueReference:
        case Type::Kind::RvalueReference:
        case Type::Kind::Array:
            t = r.operand;
            continue;
        case Type::Kind::Function: {
            CheckedSpan<const QualifiedType> p =
                analysis.type_table.parameters(t.unqualified());
            for (uint32_t i = 0; i < r.parameter_count; i++)
                if (!parameter_repeats(p, i) && type_without_linkage(p[i]))
                    return true;
            t = r.operand;
            continue;
        }
        default:
            return false;
        }
    }
}

bool defined_elsewhere(sema::Declared e)
{
    return !sema::current_analysis().entity_table[e].defined ||
           sema::current_analysis().explicitly_instantiated(e) ==
               EntityDetails::InstantiationKind::Declaration;
}

SymbolLinkage symbol_linkage_of(sema::Declared e)
{
    const SemanticAnalysis &analysis = sema::current_analysis();
    const Entity &x = analysis.entity_table[e];
    SymbolLinkage out;
    if (x.linkage_of_name == Entity::Linkage::Internal)
        out.storage = SymbolStorage::Local;
    /* [impl.clang] clang gives an overloadable function a mangled
       name even with C language linkage; its definition here (glibc's
       static fortify printf, beside the library's printf) keeps the plain
       name, so it must be local.  Not an extern inline gnu_inline one
       (glibc's fortify read): it is never emitted, its address and calls
       are the library's; local, it was emitted where its address was
       taken, and its __read_alias call (asm "read") bound to itself */
    else if (x.defined && x.c_language_linkage &&
             x.gnu_flags.has(GnuFlag::Overloadable) &&
             !(x.gnu_flags.has(GnuFlag::InlineDefinition) && x.inline_))
        out.storage = SymbolStorage::Local;
    /* [impl.clang]: an entity whose type has no linkage (an unnamed
       class's) cannot be named in another translation unit, so its symbol
       is local, its name unmangled as an external one's */
    /* (a deduced return type is not part of the declared type,
       [dcl.spec.auto]/3: a function returning a closure keeps its
       linkage) */
    else if (x.defined && !x.placeholder_return && type_without_linkage(x.type))
        out.storage = SymbolStorage::Local;
    else if (!x.defined && x.kind == Entity::Kind::Variable)
        out.storage = SymbolStorage::Declared;
    /* [basic.def.odr]/11: an inline function or variable is defined in
       every translation unit that odr-uses it: emitted where referenced,
       weak so that the copies link as one, in a COMDAT group
       ([abi:vague-inline]) */
    EntityDetails::InstantiationKind explicit_ =
        analysis.explicitly_instantiated(analysis.declared_of(e));
    if (explicit_ == EntityDetails::InstantiationKind::Definition) {
        /* [temp.explicit]/10's explicit instantiation definition: emitted
           whether used or not, weak (clang's weak_odr) */
        out.weak = true;
        out.comdat = true;
    } else if (explicit_ == EntityDetails::InstantiationKind::Declaration &&
               x.kind == Entity::Kind::Variable) {
        out.storage = SymbolStorage::Declared;
    } else if (x.inline_ &&
               explicit_ != EntityDetails::InstantiationKind::Declaration &&
               !x.gnu_flags.has(GnuFlag::InlineDefinition)) {
        /* (an inline gnu_inline function is not emitted at all: a plain
           global symbol, C's GNU extern inline, gnu_attributes) */
        out.linkonce = true;
        out.weak = true;
        out.comdat = true;
    }
    /* [depr.static.constexpr]/1, [dcl.constexpr]/1 [impl.clang]: an inline
       member's redeclaration at namespace scope, and a definition there
       that adds constexpr, emitted here, weak (weak_odr) */
    for (sema::Variable member : analysis.weak_static_members)
        if (member == e) {
            out.linkonce = false;
            out.weak = true;
            out.comdat = true;
        }
    /* [class.local]: a member of a local class has no linkage
       ([basic.link]/8); [impl.clang] its symbol is local unless the
       outermost function the class is in is inline or templated (then
       its copies link as one); so is a member of a closure type of
       namespace scope, unless an inline variable's initializer has it */
    /* [impl.clang] a friend defined with a local type in its signature has
       a local symbol (no other translation unit has the type) */
    if (analysis.as_function(e) &&
        analysis.function_of(e).defined_by_friend() &&
        analysis.type_without_external_linkage(x.type, true, true))
        out = {.storage = SymbolStorage::Local};
    const Entities &table = analysis.entity_table;
    if ((next_enclosing_function(table, e) ||
         (!x.enclosing.is_global() &&
          (table[x.enclosing].details().lambda ||
           (table[x.enclosing].kind == Entity::Kind::ClassType &&
            table[x.enclosing].instantiation &&
            analysis.type_without_external_linkage(table[x.enclosing].type,
                                                   true, true))))) &&
        !visible_local_class(table, x.enclosing))
        out = {.storage = SymbolStorage::Local};
    if (x.defined && analysis.unit_local(analysis.declared_of(e)))
        out.storage = SymbolStorage::Local;
    /* a local symbol is nothing another unit's replaces */
    if (out.storage == SymbolStorage::Local)
        out = {.storage = SymbolStorage::Local};
    return out;
}

} // namespace cplusplus
