/* symbol-visibility.cpp: the ELF visibility of an entity's or class's symbol, from the analysis alone (symbol-visibility.h) */
#include "frontend/cplusplus/symbol-visibility.h"

namespace cplusplus
{

/* ---- [impl.clang] visibility ---------------------------------------- */

/* ELF's symbol visibilities (STV_*), as the code generator takes them */
namespace
{
constexpr int stv_default = 0, stv_protected = 3, stv_hidden = 2;
} // namespace

/* STV_* by how restrictive: default, protected, hidden */
static int visibility_rank(int v)
{
    if (v == stv_hidden)
        return 2;
    if (v == stv_protected)
        return 1;
    return 0;
}

static int more_restrictive(int a, int b)
{
    if (visibility_rank(b) > visibility_rank(a))
        return b;
    return a;
}

static int flag_visibility(GnuFlags gnu_flags)
{
    if (gnu_flags.has(GnuFlag::HiddenVisibility))
        return stv_hidden;
    if (gnu_flags.has(GnuFlag::ProtectedVisibility))
        return stv_protected;
    if (gnu_flags.has(GnuFlag::DefaultVisibility))
        return stv_default;
    return -1;
}

int VisibilityRules::pragma_visibility(EntityIndex k) const
{
    const Entity &x = analysis.entity_table[k];
    for (DeclarationIndex at = x.first_declaration; at;
         at = analysis.entity_table.declaration(at).next) {
        const EntityDeclaration &d = analysis.entity_table.declaration(at);
        if (d.after_definition)
            break;
        int v = flag_visibility(
            analysis.pragma_visibility(SyntaxRef(d.node).first_token()));
        if (v >= 0)
            return v;
    }
    return -1;
}

int VisibilityRules::own_visibility(EntityIndex k) const
{
    const Entity &x = analysis.entity_table[k];
    int v = flag_visibility(x.gnu_flags);
    if (v >= 0 || !analysis.visibility_pragmas())
        return v;
    /* [impl.clang]: a class member that is no type has its class's */
    bool type = x.kind == Entity::Kind::ClassType ||
                x.kind == Entity::Kind::Enumeration;
    if (!type) {
        if (x.kind != Entity::Kind::Function &&
            x.kind != Entity::Kind::Variable)
            return -1;
        if (!x.enclosing.is_global() &&
            analysis.entity_table[x.enclosing].kind == Entity::Kind::ClassType)
            return -1;
    }
    /* (a class's own is among its flags: its definition's, wherever it is
       instantiated) */
    if (x.kind != Entity::Kind::ClassType)
        v = pragma_visibility(k);
    if (v < 0)
        if (auto of = analysis.specialized_template(k))
            v = pragma_visibility(of->index());
    return v;
}

/* the outermost function e is in, 0 for an entity of a class or namespace */
static EntityIndex outermost_function(const Entities &table, EntityIndex e)
{
    EntityIndex found = 0;
    for (EntityIndex k = table[e].enclosing; k; k = table[k].enclosing)
        if (table[k].kind == Entity::Kind::Function)
            found = k;
    return found;
}

int VisibilityRules::attributed_visibility(EntityIndex k, bool classes) const
{
    for (; k; k = analysis.entity_table[k].enclosing) {
        /* [impl.clang]: a local class has its outermost function's */
        if (analysis.entity_table[k].kind == Entity::Kind::ClassType)
            if (EntityIndex f = outermost_function(analysis.entity_table, k))
                k = f;
        const Entity &x = analysis.entity_table[k];
        if (!classes && x.kind == Entity::Kind::ClassType)
            continue;
        int v = own_visibility(k);
        if (v >= 0)
            return v;
    }
    return -1;
}

int VisibilityRules::type_visibility(QualifiedType t, uint32_t depth) const
{
    /* (a bound on the types inside template arguments of types) */
    if (depth > 8)
        return stv_default;
    const struct Type &y = analysis.type_table[t.unqualified()];
    switch (y.kind) {
    case Type::Kind::Array:
    case Type::Kind::Pointer:
    case Type::Kind::LvalueReference:
    case Type::Kind::RvalueReference:
    case Type::Kind::Atomic:
        return type_visibility(y.operand, depth + 1);
    case Type::Kind::PointerToMember: {
        int v = type_visibility(y.operand, depth + 1);
        if (y.entity)
            v = more_restrictive(
                v, type_visibility(analysis.entity_table[y.entity].type,
                                   depth + 1));
        return v;
    }
    case Type::Kind::ClassType:
    case Type::Kind::Enumeration: {
        if (!y.entity)
            return stv_default;
        int v = attributed_visibility(y.entity, true);
        if ((analysis.entity_table[y.entity].gnu_flags &
             gnu_type_visibility_default))
            v = stv_default;
        /* [impl.clang]: a namespace's type_visibility("default")
           (libc++'s namespace std) is its types' */
        for (EntityIndex k = analysis.entity_table[y.entity].enclosing;
             v < 0 && k; k = analysis.entity_table[k].enclosing)
            if (analysis.entity_table[k].gnu_flags &
                gnu_type_visibility_default)
                v = stv_default;
        if (v < 0)
            v = default_visibility;
        for (EntityIndex k = y.entity; k;
             k = analysis.entity_table[k].enclosing)
            v = more_restrictive(v, arguments_visibility(k, depth + 1));
        return v;
    }
    default:
        return stv_default;
    }
}

/* [impl.clang]: an explicitly instantiated or specialized class with an
   explicit visibility (the attribute or type_visibility of its template, or
   its own) takes none from its template arguments' types (clang's
   hasExplicitVisibilityAlready; libc++'s extern template class
   _LIBCPP_EXTERN_TEMPLATE_TYPE_VIS basic_filebuf<char>).  An implicit
   instantiation is still narrowed by them (Box<H> of a hidden H) */
static bool instantiation_visibility_decides(const SemanticAnalysis &a,
                                             EntityIndex k)
{
    const Entity &x = a.entity_table[k];
    if (x.kind != Entity::Kind::ClassType)
        return false;
    if (x.details().explicitly_instantiated ==
            EntityDetails::InstantiationKind::None &&
        !a.is_explicit_specialization(a.class_of(k)))
        return false;
    return flag_visibility(x.gnu_flags) >= 0 ||
           x.gnu_flags.any(gnu_type_visibility_default);
}

int VisibilityRules::arguments_visibility(EntityIndex k, uint32_t depth) const
{
    int v = stv_default;
    if (!analysis.entity_table[k].instantiation ||
        instantiation_visibility_decides(analysis, k))
        return v;
    uint32_t count =
        analysis.specialization_argument_count(analysis.declared_of(k));
    for (uint32_t i = 0; i < count; i++)
        if (analysis.specialization_argument_is_type(analysis.declared_of(k),
                                                     i))
            v = more_restrictive(
                v, type_visibility(analysis.specialization_argument(
                                       analysis.declared_of(k), i),
                                   depth));
    return v;
}

SymbolVisibility VisibilityRules::named(int stv)
{
    if (stv == stv_hidden)
        return SymbolVisibility::Hidden;
    if (stv == stv_protected)
        return SymbolVisibility::Protected;
    return SymbolVisibility::Default;
}

Optional<SymbolVisibility> VisibilityRules::of_entity(EntityIndex e) const
{
    const Entity &x = analysis.entity_table[e];
    /* [ext:gnu_attributes] [impl.clang]: the declaration's own
       visibility attribute decides */
    int v = own_visibility(e);
    EntityIndex around = x.enclosing;
    /* [impl.clang]: a static local variable has its outermost function's,
       whatever its own attribute or a pragma says: every module that has the
       function is to use one object */
    if (x.kind == Entity::Kind::Variable &&
        x.linkage_of_name == Entity::Linkage::None)
        if (EntityIndex f = outermost_function(analysis.entity_table, e)) {
            v = -1;
            around = f;
        }
    /* [ext:gnu_attributes] [impl.clang]: an explicit instantiation's own
       visibility("default") (libc++'s extern template
       _LIBCPP_EXPORTED_FROM_ABI of a hidden function template) is over the
       template's, which instantiating the definition merges back in */
    if (around == x.enclosing && x.gnu_flags.has(GnuFlag::DefaultVisibility) &&
        x.gnu_flags.has(GnuFlag::HiddenVisibility) &&
        x.details().explicitly_instantiated !=
            EntityDetails::InstantiationKind::None)
        v = stv_default;
    bool decided = v >= 0;
    if (!decided) {
        /* -fvisibility-inlines-hidden: an inline function is hidden; a
           member function whatever its class says, one at namespace
           scope unless its namespace has a visibility attribute */
        bool member =
            !x.enclosing.is_global() &&
            analysis.entity_table[x.enclosing].kind == Entity::Kind::ClassType;
        /* [impl.clang]: a member of an explicitly instantiated class
           specialization whose class has a visibility attribute (the
           template's or the instantiation's) keeps it, inline or not */
        /* (a member template's specialization is not the class's to
           instantiate, [temp.explicit]/10: x.instantiation) */
        bool explicit_class = member && !x.implicit && !x.instantiation &&
                              analysis.entity_table[x.enclosing]
                                      .details()
                                      .explicitly_instantiated !=
                                  EntityDetails::InstantiationKind::None &&
                              attributed_visibility(x.enclosing, true) >= 0;
        /* [impl.clang]: not an inline gnu_inline function (glibc's
           <ctype.h> at -O): its symbol is the external definition's */
        bool gnu_inline = x.gnu_flags.has(GnuFlag::InlineDefinition);
        if (inlines_hidden && x.kind == Entity::Kind::Function && x.inline_ &&
            !x.inline_for_linkage && !explicit_class && !gnu_inline) {
            if (!member)
                v = attributed_visibility(x.enclosing, false);
            if (v < 0)
                v = stv_hidden;
        } else {
            v = attributed_visibility(around, true);
        }
        decided = v >= 0;
        if (!decided)
            v = default_visibility;
        /* a specialization's (and a member of one's) is no wider than
           its template arguments' types' */
        for (EntityIndex k = e; k; k = analysis.entity_table[k].enclosing) {
            int narrowed = more_restrictive(v, arguments_visibility(k, 0));
            if (narrowed != v)
                decided = true;
            v = narrowed;
        }
    }
    if (!decided)
        return none_value;
    return named(v);
}

Optional<SymbolVisibility> VisibilityRules::of_class(TypeIndex t) const
{
    int v = type_visibility(QualifiedType::make(t, cv_none), 0);
    if (v == default_visibility &&
        !(analysis.type_table[t].kind == Type::Kind::ClassType &&
          analysis.type_table[t].entity &&
          (attributed_visibility(analysis.type_table[t].entity, true) >= 0 ||
           (analysis.entity_table[analysis.type_table[t].entity].gnu_flags &
            gnu_type_visibility_default))))
        return none_value;
    return named(v);
}

} // namespace cplusplus
