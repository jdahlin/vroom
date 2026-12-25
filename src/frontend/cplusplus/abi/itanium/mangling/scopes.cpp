/*
 * mangling/scopes.cpp: [abi:mangling-scope] <local-name> and <discriminator>; [abi:closure-types].
 */
#include "mangling-internal.h"
#include "frontend/cplusplus/print.h"

namespace cplusplus
{

/* the function whose definition a block-scope entity is declared in: the
   enclosing block scopes end at its parameter scope, whose enclosing entity
   is the function (function_body); 0 for an entity not in a function */
EntityIndex enclosing_function(const Entities &table, EntityIndex e)
{
    EntityIndex s = table[e].enclosing;
    while (s && table[s].kind == Entity::Kind::BlockScope)
        s = table[s].enclosing;
    if (s && table[s].kind == Entity::Kind::Function)
        return s;
    return 0;
}

EntityIndex next_enclosing_function(const Entities &table, EntityIndex f)
{
    EntityIndex k = table[f].enclosing;
    if (!k || table[k].kind != Entity::Kind::ClassType)
        return 0;
    while (!table[k].enclosing.is_global() &&
           table[table[k].enclosing].kind == Entity::Kind::ClassType)
        k = table[k].enclosing;
    return enclosing_function(table, k);
}

bool visible_local_class(const Entities &table, EntityIndex c)
{
    if (table[c].details().default_argument_definition)
        return table[c].details().default_argument_definition == 1;
    if (table[c].details().closure_variable ||
        table[c].details().default_argument_parameter)
        return true;
    /* (a class nested in a local class: as a member of it) */
    EntityIndex f = next_enclosing_function(table, c);
    if (!f)
        f = enclosing_function(table, c);
    if (!f)
        return false;
    for (EntityIndex g = next_enclosing_function(table, f); g;
         g = next_enclosing_function(table, g))
        f = g;
    /* (a static inline function, or one of an unnamed namespace, is no
       other unit's) */
    if (table[f].linkage_of_name == Entity::Linkage::Internal &&
        !table[f].instantiation)
        return false;
    return table[f].inline_ || table[f].instantiation;
}

/* Find the outermost class in the function's scope. */
EntityIndex
ItaniumMangler::local_function(EntityIndex e,
                               Optional<EntityIndex &> local_class) const
{
    const Entities &table = analysis.entity_table;
    EntityIndex c = e;
    /* (a local enumeration is a local entity as a class is,
       [basic.scope.block]; one of a class goes with its class) */
    if (is_enum_entity(c)) {
        if (is_class_entity(table[c].enclosing))
            c = table[c].enclosing;
    } else if (!is_class_entity(c))
        c = table[c].enclosing;
    while (c && is_class_entity(c) && is_class_entity(table[c].enclosing))
        c = table[c].enclosing;
    if (!c || (!is_class_entity(c) && !is_enum_entity(c)))
        return 0;
    EntityIndex function = enclosing_function(table, c);
    if (function && local_class)
        local_class.value() = c;
    return function;
}

/* [abi:mangling-scope]: count earlier classes and enumerations with the
   same name in the function. Unnamed ones have their own sequence, separate from lambdas. */
uint64_t ItaniumMangler::local_class_ordinal(EntityIndex c,
                                             EntityIndex function) const
{
    const Entities &table = analysis.entity_table;
    if (c.index() < analysis.local_entity_ordinals.size() &&
        analysis.local_entity_ordinals[c.index()])
        return analysis.local_entity_ordinals[c.index()] - 1;
    uint32_t name = table[c].name;
    if (!name)
        name = table[c].details().linkage_name;
    uint64_t ordinal = 0;
    /* what is local to the function was made after it: a scan from the
       first entity made mangling quadratic in a large translation unit */
    for (EntityIndex other{function.index() + 1}; other < c; other++) {
        const Entity &x = table[other];
        uint32_t other_name = x.name;
        if (!other_name)
            other_name = x.details().linkage_name;
        if ((x.kind == Entity::Kind::ClassType ||
             x.kind == Entity::Kind::Enumeration) &&
            !x.details().lambda && other_name == name &&
            enclosing_function(table, other) == function)
            ordinal++;
    }
    keep_local_entity_ordinal(c, ordinal);
    return ordinal;
}

/* local_entity_ordinals' entry for e */
void ItaniumMangler::keep_local_entity_ordinal(EntityIndex e,
                                               uint64_t ordinal) const
{
    if (ordinal >= UINT32_MAX)
        return;
    OwnedArray<uint32_t> &kept = analysis.local_entity_ordinals;
    while (kept.size() <= e.index())
        kept.append(0);
    kept[e.index()] = static_cast<uint32_t>(ordinal + 1);
}

void ItaniumMangler::local_class_discriminator(EntityIndex c,
                                               EntityIndex function)
{
    const Entity &x = analysis.entity_table[c];
    if (x.details().lambda || (!x.name && !x.details().linkage_name))
        return;
    if (uint64_t ordinal = local_class_ordinal(c, function))
        enc.discriminator(ordinal - 1);
}

/* [abi:mangling-scope]: Z <function encoding> E, the scope of a
   <local-name>; main's encoding is its name alone (local_name) */
bool ItaniumMangler::local_name_scope(sema::Function function)
{
    const Entity &f = analysis.entity_table[function];
    size_t length = 0;
    const char *identifier = spelling(f.name, &length);
    bool is_main = f.enclosing.is_global() && length == 4 &&
                   !memcmp(identifier, "main", 4);

    size_t used = written_tags.used.size();
    size_t spelled = written_tags.spelled.size();
    enc.write(Terminal::ZLocalName);
    /* [impl.clang] a constructor or destructor as a context is the
       complete object's (C1, D1), whichever variant holds the entity */
    ScopedValue<int> complete(ctor_dtor_variant, 1);
    if (is_main) {
        if (!unqualified_name(function))
            return false;
    } else if (!encoding(function))
        return false;
    /* [impl.clang] the entity in it has the tags the encoding spells, not
       those of the namespaces it names */
    written_tags.used.truncate(used);
    for (size_t i = spelled; i < written_tags.spelled.size(); i++)
        written_tags.used.append(written_tags.spelled[i]);
    enc.write(Terminal::EEnd);
    return true;
}

/*
 * [abi:mangling-scope]:
 *
 *     <local-name> ::= Z <function encoding> E <entity name> [<discriminator>]
 *
 * The entity's name is mangled as if the function were the global scope:
 * an unscoped name for a variable declared directly in it.  When several
 * entities of the function have the same name (in different blocks), the
 * section numbers them in lexical order and gives the second and later a
 * discriminator, the n-th one's number being n - 2.  The ones numbered
 * here are the function's static local variables, the only local entities
 * with a symbol in S1.
 */
bool ItaniumMangler::local_name(sema::Declared e, sema::Function function)
{
    const Entities &table = analysis.entity_table;
    const Entity &x = table[e];
    if (x.kind != Entity::Kind::Variable || x.automatic)
        return false;
    if (!local_name_scope(function))
        return false;
    if (!unqualified_name(e))
        return false;
    uint64_t earlier = 0;
    if (e.index().index() < analysis.local_entity_ordinals.size() &&
        analysis.local_entity_ordinals[e.index().index()]) {
        earlier = analysis.local_entity_ordinals[e.index().index()] - 1;
    } else {
        /* those of the name alone: a scan of every entity made since the
           function was quadratic in a large translation unit */
        for (uint32_t i = table.first_named(x.name);
             i && i - 1 < e.index().index(); i = table.after_named(i)) {
            EntityIndex other{i - 1};
            if (function < other &&
                table[other].kind == Entity::Kind::Variable &&
                !table[other].automatic &&
                !table[other].enclosing.is_global() &&
                table[table[other].enclosing].kind ==
                    Entity::Kind::BlockScope &&
                enclosing_function(table, other) == function)
                earlier++;
        }
        keep_local_entity_ordinal(e, earlier);
    }
    if (earlier)
        enc.discriminator(earlier - 1);
    return true;
}

/*
 * [abi:closure-types]: "In the following contexts, however, the
 * one-definition rule requires closure types in different translation
 * units to "correspond": ... the bodies of inline or templated functions"
 * (a lambda's function call operator is inline: one in a lambda's body
 * too); a closure type elsewhere is "unique to the translation unit".
 */
void ItaniumMangler::default_argument_scope(EntityIndex local_class)
{
    uint32_t parameter =
        analysis.entity_table[local_class].details().default_argument_parameter;
    if (!parameter || analysis.entity_table[local_class]
                          .details()
                          .default_argument_definition)
        return;
    enc.write(Terminal::DDefaultArgument);
    if (parameter > 1)
        enc.number(parameter - 2);
    enc.write(Terminal::Underscore);
}

bool ItaniumMangler::closure_numbered(EntityIndex c) const
{
    const Entities &table = analysis.entity_table;
    /* [impl.clang] a default argument of a member function template
       defined outside its class: numbered only by an inline definition */
    if (uint8_t outside = table[c].details().default_argument_definition)
        return outside == 1;
    if (table[c].details().closure_variable ||
        table[c].details().default_argument_parameter)
        return true;
    /* (a member function of a local class: its enclosing function's
       too) */
    for (EntityIndex f = enclosing_function(table, c); f;
         f = next_enclosing_function(table, f))
        if (table[f].inline_ || table[f].instantiation)
            return true;
    return false;
}

/* [impl.clang]: the name of a closure type, or of an unnamed local class or
   enumeration, that is unique to the translation unit: the <source-name>
   $_N, N its number among those of its function (or of namespace scope,
   which counts others of functions too) in the order their names are first mangled (as clang's code generator mangles them) */
bool ItaniumMangler::translation_unit_number(EntityIndex c)
{
    const Entities &table = analysis.entity_table;
    if (!analysis.number_closures)
        return false;
    EntityIndex context = enclosing_function(table, c);
    size_t n = 0;
    bool seen = false;
    for (EntityIndex k : analysis.unnumbered_closures) {
        if (k == c) {
            seen = true;
            break;
        }
        /* ([impl.clang] a generic lambda's closure of a function takes
           a number of the translation unit's too, and an unnamed class or
           enumeration of namespace scope counts every one before it) */
        if (enclosing_function(table, k) == context ||
            (!context && (!table[c].details().lambda ||
                          (table[k].details().lambda &&
                           table[table[k].details().call_operator].kind ==
                               Entity::Kind::TemplateEntity))))
            n++;
    }
    if (!seen && !finding_tags)
        analysis.unnumbered_closures.append(analysis.declared_of(c));
    OwnedBuffer written;
    print(written.get(), "$_", static_cast<unsigned long long>(n));
    enc.source_name(written.data(), written.size());
    return true;
}

/*
 * [abi:closure-types]:
 *
 *     <closure-type-name> ::= Ul <lambda-sig> E [ <nonnegative number> ] _
 *     <lambda-sig> ::= <parameter type>+
 *
 * "The number is omitted for the first closure type with a given
 * <lambda-sig> in a given context; it is n-2 for the nth closure type (in
 * lexical order) with that same <lambda-sig> and context."  A closure type
 * unique to the translation unit has no encoding in the ABI
 * (translation_unit_number).
 */
/* whether two types of lambda parameters have one encoding: the same type,
   or template parameters of one position (<template-param>: a generic
   lambda's invented parameters are each its own), through pointers and
   references */
static bool same_lambda_parameter(QualifiedType a, QualifiedType b)
{
    const SemanticAnalysis &analysis = sema::current_analysis();
    if (a == b)
        return true;
    if (a.cv() != b.cv())
        return false;
    const struct Type &x = analysis.type_table[a.unqualified()];
    const struct Type &y = analysis.type_table[b.unqualified()];
    if (x.kind != y.kind)
        return false;
    switch (x.kind) {
    case Type::Kind::TemplateParameter:
        return analysis.entity_table[x.entity].value ==
               analysis.entity_table[y.entity].value;
    case Type::Kind::Pointer:
    case Type::Kind::LvalueReference:
    case Type::Kind::RvalueReference:
    case Type::Kind::PackExpansion: /* (Dp <type>: auto... of one position) */
        return same_lambda_parameter(x.operand, y.operand);
    default:
        return false;
    }
}

/* [abi:closure-types]: two <lambda-sig>s alike */
static bool same_lambda_signature(TypeIndex a, TypeIndex b)
{
    const SemanticAnalysis &analysis = sema::current_analysis();
    const struct Type &x = analysis.type_table[a];
    const struct Type &y = analysis.type_table[b];
    if (x.variadic != y.variadic || x.parameter_count != y.parameter_count)
        return false;
    for (uint32_t i = 0; i < x.parameter_count; i++)
        if (!same_lambda_parameter(analysis.type_table.parameters(a)[i],
                                   analysis.type_table.parameters(b)[i]))
            return false;
    return true;
}

/* whether closure type c's lambda has template-param-decls or a
   requires-clause of its own in its <lambda-sig> */
bool ItaniumMangler::explicit_head(sema::Class c) const
{
    const Entities &table = analysis.entity_table;
    EntityIndex call = table[c].details().call_operator;
    if (table[call].kind != Entity::Kind::TemplateEntity)
        return false;
    if (analysis.template_parameter_count(analysis.declared_of(call)) !=
        analysis.invented_parameter_count(table[c].details().lambda))
        return true;
    bool trailing = false;
    return static_cast<bool>(
        analysis.lambda_constraint(table[c].details().lambda, trailing));
}

bool ItaniumMangler::closure_type_name(sema::Class c)
{
    const Entities &table = analysis.entity_table;
    EntityIndex call = table[c].details().call_operator;
    if (!call)
        return false;
    if (!closure_numbered(c))
        return translation_unit_number(c);
    /* [impl.clang] the context of a closure type in an inline variable's
       initializer (the ABI's later data-member-prefix): the variable's
       <source-name> and M */
    EntityIndex variable = table[c].details().closure_variable;
    if (variable) {
        if (!source_name(table[variable].name))
            return false;
        /* [impl.clang] a variable template's specialization: its arguments
           after the name */
        if (table[variable].instantiation) {
            add_candidate(analysis.specialized_template(variable).value());
            if (!template_args(variable))
                return false;
        }
        enc.write(Terminal::MClosurePrefix);
        Candidate x;
        x.scope = variable;
        enc.add_candidate(x);
    }
    enc.write(Terminal::UlClosureType);
    /* [impl.clang] (the ABI's later template-param-decl) before the
       parameter types, one per template-parameter of a lambda's
       template-parameter-list: Ty for a type-parameter (the only ones
       analysed) */
    if (table[call].kind == Entity::Kind::TemplateEntity) {
        /* ([impl.clang] the invented ones of an auto parameter have none) */
        uint32_t explicit_count =
            analysis.template_parameter_count(analysis.declared_of(call)) -
            analysis.invented_parameter_count(table[c].details().lambda);
        /* the template-param-decls: Ty or Tk and the concept, Tn and the
           type, Tp before a pack's */
        for (uint32_t i = 0; i < explicit_count; i++) {
            bool pack = false;
            QualifiedType value_type;
            SemanticAnalysis::TemplateParameterFormKind kind =
                analysis.template_parameter_kind(
                    analysis.template_name_of(call), i, pack, value_type);
            SyntaxRef q = analysis.parameter_type_constraint(
                analysis.template_name_of(call), i);
            if (kind == SemanticAnalysis::TemplateParameterFormKind::Template)
                return false;
            if (pack)
                enc.write(Terminal::TpPackParameterDecl);
            if (q) {
                /* (its names are looked up from the call operator) */
                ScopedValue<EntityIndex> own(encoding_template, call);
                if (!constrained_parameter_decl(analysis.declared_of(call), q))
                    return false;
            } else if (kind ==
                       SemanticAnalysis::TemplateParameterFormKind::Type) {
                enc.write(Terminal::TyTypeParameterDecl);
            } else {
                enc.write(Terminal::TnNonTypeParameterDecl);
                if (!type(value_type))
                    return false;
            }
        }
        /* [impl.clang] the template-head's requires-clause: Q and its
           expression */
        bool trailing = false;
        SyntaxElement constraint =
            analysis.lambda_constraint(table[c].details().lambda, trailing);
        if (constraint && !trailing) {
            enc.write(Terminal::QRequiresClause);
            if (!expression_of_constraint(analysis.declared_of(call),
                                          constraint))
                return false;
        }
    }
    QualifiedType signature = table[call].type;
    if (!bare_function_type(signature))
        return false;
    enc.write(Terminal::EEnd);
    EntityIndex context = enclosing_function(table, c);
    uint64_t earlier = 0;
    for (EntityIndex other : analysis.closure_entities) {
        if (other >= c)
            break;
        const Entity &k = table[other];
        if (k.kind != Entity::Kind::ClassType || !k.details().lambda ||
            !k.details().call_operator ||
            enclosing_function(table, other) != context ||
            k.details().closure_variable != variable ||
            k.details().default_argument_parameter !=
                table[c].details().default_argument_parameter)
            continue;
        /* (a default member initializer analysed in each constructor: the
           one closure type of its lambda-expression) */
        if (variable && !table[variable].inline_ &&
            k.details().lambda == table[c].details().lambda)
            continue;
        const struct Type &a = record(table[k.details().call_operator].type);
        const struct Type &b = record(signature);
        /* (a template-head of its own, template-param-decls or a
           requires-clause, is part of the <lambda-sig>: only lambdas
           without one are alike by their parameters' positions) */
        bool positional =
            !explicit_head(c) && !explicit_head(analysis.class_of(other));
        bool alike = false;
        if (positional)
            alike = same_lambda_signature(
                table[k.details().call_operator].type.unqualified(),
                signature.unqualified());
        else
            alike = same_parameters(
                analysis.type_table,
                table[k.details().call_operator].type.unqualified(),
                signature.unqualified());
        if (a.variadic == b.variadic && alike)
            earlier++;
    }
    if (earlier)
        enc.number(earlier - 1);
    enc.write(Terminal::Underscore);
    return true;
}

} // namespace cplusplus
