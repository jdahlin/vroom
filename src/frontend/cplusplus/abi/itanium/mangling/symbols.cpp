/*
 * mangling/symbols.cpp: [abi:mangling-structure] a symbol's <mangled-name> and <encoding>, and
 * [abi:mangling-special]'s special names; the entry points (sema.h).
 */
#include <utility>

#include "mangling-internal.h"

namespace cplusplus
{

/*
 * [abi:mangling-structure]:
 *
 *     <mangled-name> ::= _Z <encoding>
 *
 * The section exempts two kinds of names from mangling: those of entities
 * with C language linkage, and those of variables of the global namespace;
 * their symbol is the identifier.  main is not mangled either: its symbol
 * is the one the C run-time calls ([basic.start.main]/1 makes it the
 * program's start, and every Itanium implementation spells it main).
 */
bool ItaniumMangler::anonymous_union_variable(sema::Declared e) const
{
    const Entity &x = analysis.entity_table[e];
    if (x.kind != Entity::Kind::Variable || x.name == 0)
        return false;
    const struct Type &t = analysis.type_table[x.type.unqualified()];
    return t.kind == Type::Kind::ClassType &&
           analysis.entity_table[t.entity].details().anonymous_object == e;
}

bool ItaniumMangler::mangled_name(sema::Declared e)
{
    const Entity &x = analysis.entity_table[e];
    if (x.kind == Entity::Kind::None)
        return refuse("an entity the analysis no longer knows (its name "
                      "held by a declaration it did not analyse)");
    /* [impl.clang] a name attached to a named module carries its
       module-name (W1X in _ZW1X1fi, the ABI's proposal for modules): no
       rule yet */
    if (analysis.module_keyword_found)
        return refuse("a name in a named module's purview");
    if (x.kind != Entity::Kind::Variable && x.kind != Entity::Kind::Function)
        return refuse("an entity that is neither a function nor a variable");
    if (x.details().typeinfo_of)
        return typeinfo_name(x.details().typeinfo_of);
    if (x.details().template_parameter_object)
        return template_parameter_object_name(e);
    /* (a closure type's constructor or destructor has its class's name:
       none) */
    /* (a structured binding declaration's variable e: its bindings'
       names, unqualified_name_without_tags) */
    bool binding =
        x.kind == Entity::Kind::Variable && x.details().binding_count;
    if (!x.name && x.special == Entity::SpecialMember::None && !binding)
        return false;
    size_t length = 0;
    const char *identifier = "";
    if (x.name)
        identifier = spelling(x.name, &length);
    /* an entity of the global namespace: a variable of another namespace
       is mangled, as is a function named main there */
    bool global = x.enclosing.is_global();
    bool is_main = x.kind == Entity::Kind::Function && length == 4 &&
                   !memcmp(identifier, "main", 4);
    /* [impl.clang]: a variable of the global namespace with internal
       linkage is mangled all the same (_ZL1x), so that it cannot collide
       with an extern "C" name of the translation unit; GCC writes x */
    bool internal_variable = x.kind == Entity::Kind::Variable &&
                             x.linkage_of_name == Entity::Linkage::Internal;
    if (x.unnamed_type_linkage)
        internal_variable = false;
    /* [impl.clang] a static anonymous union variable: _Z1i, the name of its
       first member, no L, though the symbol is local */
    bool anonymous_union = anonymous_union_variable(e);
    /* [dcl.link]/7: "At most one function with a particular name can have
       C language linkage.  Two declarations for a function with C language
       linkage with the same function name ... that appear in different
       namespace scopes refer to the same function": its symbol is its
       name in any namespace, and so a variable's */
    /* (a variable template's specialization is mangled, _Z2piIdE) */
    bool specialization = x.kind == Entity::Kind::Variable && x.instantiation;
    if (x.c_language_linkage ||
        (global && !internal_variable && !anonymous_union && !specialization &&
         !binding &&
         ((x.kind == Entity::Kind::Variable && !has_abi_tag(e)) || is_main))) {
        enc.unmangled(identifier, length);
        return true;
    }
    enc.write(Terminal::UnderscoreZMangledName);
    return encoding(e);
}

/*
 * [abi:mangling-structure]:
 *
 *     <encoding> ::= <function name> <bare-function-type>
 *                ::= <data name>
 *
 * A variable's encoding has no type.
 */
bool ItaniumMangler::encoding(sema::Declared e)
{
    ScopedValue<EntityIndex> outer(derived_for);
    ScopedValue<bool> outer_type(type_tagged);
    OwnedArray<TokenIndex> outer_tags = std::move(derived_tags);
    find_derived_tags(e);
    bool written = encoding_with_tags(e);
    derived_tags = std::move(outer_tags);
    return written;
}

bool ItaniumMangler::encoding_with_tags(sema::Declared e)
{
    const Entity &x = analysis.entity_table[e];
    if ((x.kind == Entity::Kind::Function ||
         x.kind == Entity::Kind::Variable) &&
        x.instantiation)
        return encoding_of_specialization(e);
    /* [impl.clang] a function whose symbol is not mangled (C language
       linkage, main; mangled_name), named in an <expr-primary>'s L _Z
       <encoding> E: its unqualified name alone, no function type, in any
       namespace ([dcl.link]/7) */
    if (x.kind == Entity::Kind::Function && x.name && !x.instantiation) {
        size_t length = 0;
        const char *identifier = spelling(x.name, &length);
        bool is_main = x.enclosing.is_global() && length == 4 &&
                       !memcmp(identifier, "main", 4);
        if (x.c_language_linkage || is_main)
            return source_name(x.name);
    }
    if (!name(e))
        return false;
    if (x.kind == Entity::Kind::Variable)
        return true;
    ScopedValue<bool> plain(plain_signature, plain_signature || type_tagged);
    if (!enable_if_qualifier(e))
        return false;
    if (!bare_function_type(x.type))
        return false;
    /* ([impl.clang] an explicit specialization of the member,
       template<> R C<A>::f(), declares no requires-clause: none) */
    if (x.kind == Entity::Kind::Function && x.first_declaration &&
        !x.enclosing.is_global() &&
        analysis.entity_table[x.enclosing].instantiation &&
        x.details().explicitly_instantiated !=
            EntityDetails::InstantiationKind::Specialization) {
        SyntaxRef declaration =
            analysis.entity_table.declaration(x.first_declaration).node;
        for (SyntaxElement part : declaration.elements()) {
            RequiresClauseClause clause;
            if (part.is_node())
                clause = part.requires_clause().clause();
            if (!clause)
                continue;
            Optional<sema::Declared> pattern =
                analysis.specialized_template(x.enclosing);
            if (!pattern)
                return false;
            enc.write(Terminal::QRequiresClause);
            /* (the class's members named in it) */
            ScopedValue<EntityIndex> members(constraint_members, x.enclosing);
            ScopedValue<EntityIndex> in_partial(partial_class, x.enclosing);
            return expression_of_constraint(pattern.value(),
                                            clause.constraint());
        }
    }
    return true;
}

/*
 * A function or variable template's specialization (a variable's has no
 * type, as above).  [abi:mangle.function-type]: a
 * template function's return type is encoded: the template's return type,
 * then its parameter types, as the template declares them (a template
 * parameter as <template-param>, type()).  [abi:mangle.name]:
 *
 *     <name> ::= <unscoped-template-name> <template-args>
 *     <nested-name> ::= N [<CV-qualifiers>] [<ref-qualifier>] <template-prefix> <template-args> E
 *     <template-prefix> ::= <prefix> <template unqualified-name>
 *
 * The template's name is a substitution candidate after its prefix,
 * before the arguments.  [abi:mangle.template-arg]:
 *
 *     <template-args> ::= I <template-arg>+ E
 *     <template-arg> ::= <type>
 */
bool ItaniumMangler::encoding_of_specialization(sema::Declared e)
{
    const Entities &table = analysis.entity_table;
    /* (a specialization named within another's arguments: the enclosing
       one's template parameters are resolved again after it) */
    ScopedValue<EntityIndex> outer_template(encoding_template,
                                            encoding_template);
    sema::Declared pattern_of = analysis.specialized_template(e).value();
    const sema::Scope scope = table[e].enclosing;
    ScopedValue<EntityIndex> in_partial(partial_class, scope);
    bool nested = !scope.is_global() && !is_std(scope);
    EntityIndex local_class = 0;
    EntityIndex local = 0;
    if (nested) {
        /* (a member function template's specialization, [temp.mem]: the
           nested-name's CV-qualifiers its own, as nested_name's) */
        const Entity &x = table[e];
        bool member = table[scope].kind == Entity::Kind::ClassType &&
                      (x.kind == Entity::Kind::Function ||
                       x.kind == Entity::Kind::Variable);
        if (table[scope].kind != Entity::Kind::NamespaceEntity && !member)
            return false;
        /* (a member of a local class: its function scope first, as
           name()'s) */
        local = local_function(e, local_class);
        if (member && local && !local_name_scope(analysis.function_of(local)))
            return false;
        enc.write(Terminal::NNestedName);
        if (member && x.nonstatic_member)
            member_cv_ref_qualifiers(x);
        else if (member && x.kind == Entity::Kind::Function &&
                 x.explicit_object)
            enc.write(Terminal::HExplicitObject);
    }
    /* [abi:mangling-compression]: a template named before (a local type's
       function, itself the specialization being named, in a parameter of
       its lambda) is its substitution, its prefix with it */
    if (!substitution(pattern_of)) {
        if (nested) {
            if (!prefix(scope))
                return false;
        } else if (!scope.is_global()) {
            enc.write(Terminal::StStdPrefix);
        }
        /* [impl.clang] a nested template's name has no tag from its type */
        if (nested)
            derived_for = 0;
        if (!unqualified_name(e))
            return false;
        Candidate c;
        c.scope = pattern_of;
        enc.add_candidate(c);
    }
    /* [impl.clang]: only a function template's specialization has the
       parameters' types ("Tn") before its arguments; a variable's has not */
    EntityIndex typed_parameters = pattern_of;
    if (table[e].kind != Entity::Kind::Function)
        typed_parameters = 0;
    /* (the parameters' types name the template's parameters, which
       their expressions resolve through it) */
    /* [abi:mangle.template-arg]'s template-args, with [impl.clang]'s
       requires-clause: I, the template-args, Q and the requires-clause's
       expression, E; the requires-clause of the template-head */
    SyntaxElement constraint =
        analysis.template_constraint(analysis.template_name_of(pattern_of));
    bool head_constraint = constraint && !table[scope].details().lambda;
    bool arguments = false;
    {
        EntityIndex arguments_template = encoding_template;
        if (typed_parameters)
            arguments_template = pattern_of;
        ScopedValue<EntityIndex> in_arguments(encoding_template,
                                              arguments_template);
        arguments = template_args(e, typed_parameters, true, UINT32_MAX,
                                  !head_constraint);
    }
    if (!arguments)
        return false;
    if (head_constraint) {
        ScopedValue<bool> in_head(in_head_constraint, true);
        /* (a member template of a class specialization names the class's
           members, __can_construct of std::allocator_traits<A>) */
        EntityIndex members = 0;
        if (is_class_entity(scope) && table[scope].instantiation)
            members = scope;
        ScopedValue<EntityIndex> in_members(constraint_members, members);
        enc.write(Terminal::QRequiresClause);
        if (!expression_of_constraint(pattern_of, constraint))
            return false;
        enc.write(Terminal::EEnd);
    }
    if (nested)
        enc.write(Terminal::EEnd);
    if (local)
        local_class_discriminator(local_class, local);
    /* a variable template's specialization: <data name> */
    if (table[e].kind == Entity::Kind::Variable)
        return true;
    ScopedValue<bool> plain(plain_signature, plain_signature || type_tagged);
    if (!enable_if_qualifier(e))
        return false;
    QualifiedType pattern = table[pattern_of].type;
    encoding_template = pattern_of;
    /* (a constructor or conversion function template's has none:
       [abi:mangle.function-type]'s exception for constructors and conversion
       operators) */
    {
        ScopedValue<bool> in_signature(in_specialization_signature, true);
        if (table[e].special == Entity::SpecialMember::None &&
            !table[e].conversion_function) {
            ScopedValue<const char *> in_return(mangling_part,
                                                "the return type");
            if (!result_type(record(pattern).operand))
                return false;
        }
        if (!bare_function_type(pattern))
            return false;
    }
    /* [impl.clang] a generic lambda's or a function template's trailing
       requires-clause: Q and its expression, after the parameters (one after its template-parameters
       is the closure type's, closure_type_name) */
    bool trailing = false;
    if (table[scope].details().lambda)
        constraint =
            analysis.lambda_constraint(table[scope].details().lambda, trailing);
    else if ((constraint = analysis.template_trailing_constraint(
                  analysis.template_name_of(pattern_of))))
        trailing = true;
    if (constraint && trailing) {
        enc.write(Terminal::QRequiresClause);
        return expression_of_constraint(pattern_of, constraint);
    }
    return true;
}

bool itanium_symbol_name(const SemanticAnalysis &analysis,
                         const Preprocessor &pp, EntityIndex e,
                         common::Buffer *out, int variant)
{
    ItaniumMangler m(analysis, pp, out, variant);
    return m.mangled_name(analysis.declared_of(e));
}

bool itanium_symbol_name(const SemanticAnalysis &analysis,
                         const Preprocessor &pp, EntityIndex e,
                         common::Buffer *out, int variant, common::Buffer *why)
{
    ItaniumMangler m(analysis, pp, out, variant);
    if (m.mangled_name(analysis.declared_of(e)))
        return true;
    if (!m.refused[0]) {
        common::buffer_string_append(why, "a construct it has no rule for");
        return false;
    }
    common::buffer_string_append(why, m.refused);
    common::buffer_string_append(why, " in ");
    common::buffer_string_append(why, m.refused_in);
    return false;
}

bool itanium_reference_temporary_name(const SemanticAnalysis &analysis,
                                      const Preprocessor &pp, EntityIndex e,
                                      uint32_t index, common::Buffer *out)
{
    ItaniumMangler m(analysis, pp, out, 2);
    return m.reference_temporary_name(analysis.declared_of(e), index);
}

bool itanium_typeinfo_name(const SemanticAnalysis &analysis,
                           const Preprocessor &pp, TypeIndex t, int what,
                           common::Buffer *out)
{
    ItaniumMangler m(analysis, pp, out, 2);
    return m.typeinfo_name(t, what);
}

bool itanium_vtable_name(const SemanticAnalysis &analysis,
                         const Preprocessor &pp, sema::Class c,
                         common::Buffer *out)
{
    ItaniumMangler m(analysis, pp, out, 2);
    return m.vtable_name(c);
}

bool itanium_vtt_name(const SemanticAnalysis &analysis, const Preprocessor &pp,
                      sema::Class c, common::Buffer *out)
{
    ItaniumMangler m(analysis, pp, out, 2);
    return m.vtt_name(c);
}

bool itanium_construction_vtable_name(const SemanticAnalysis &analysis,
                                      const Preprocessor &pp, sema::Class c,
                                      uint64_t offset, sema::Class base,
                                      common::Buffer *out)
{
    ItaniumMangler m(analysis, pp, out, 2);
    return m.construction_vtable_name(c, offset, base);
}

bool itanium_guard_variable_name(const SemanticAnalysis &analysis,
                                 const Preprocessor &pp, EntityIndex e,
                                 common::Buffer *out)
{
    ItaniumMangler m(analysis, pp, out, 0);
    return m.guard_variable_name(analysis.declared_of(e));
}

bool itanium_thunk_name(const SemanticAnalysis &analysis,
                        const Preprocessor &pp, sema::Function f, int variant,
                        int64_t adjustment, int64_t vcall, int64_t result,
                        common::Buffer *out)
{
    ItaniumMangler m(analysis, pp, out, variant);
    return m.thunk_name(f, adjustment, vcall, result);
}

void itanium_runtime_vtable_name(const SemanticAnalysis &analysis,
                                 const Preprocessor &pp, const char *name,
                                 common::Buffer *out)
{
    ItaniumMangler m(analysis, pp, out, 2);
    m.runtime_vtable_name(name);
}

} // namespace cplusplus
