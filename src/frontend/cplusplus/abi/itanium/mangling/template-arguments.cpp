/*
 * mangling/template-arguments.cpp: [abi:mangle.template-arg] <template-args> and <template-arg>.
 */
#include <algorithm>
#include "common/keep-extremum.h"

#include "mangling-internal.h"

namespace cplusplus
{

/*
 * A class template's specialization ([abi:mangle.name]):
 *
 *     <unscoped-template-name> ::= <unscoped-name>
 *     <prefix> ::= <template-prefix> <template-args>
 *
 * after the class's name, the template's name as a substitution candidate,
 * then the arguments; nothing for another class.
 */
bool ItaniumMangler::class_template_args(sema::Declared c)
{
    const Entity &x = analysis.entity_table[c];
    if ((!is_class_entity(c) &&
         x.kind != Entity::Kind::TemplateSpecialization) ||
        !x.instantiation)
        return true;
    add_candidate(analysis.specialized_template(c).value());
    return template_args(c);
}

/*
 * The type of non-type parameter i of the function template specialization
 * c, declared with the dependent type declared.  [temp.alias]/2: an alias
 * template's specialization is its type-id's type, so is_same<void,
 * void_t<T>>::value depends on no parameter; [impl.clang] clang then writes
 * the parameter's type in the specialization (enable_if_t<that, int>: i).
 * Told apart by a second mangling with each such alias as its type: where
 * that names no <template-param>, nothing else made the type dependent.
 *
 * The one place the mangler writes what it then takes back: which alias specialization is in a value-dependent
 * argument, and whether its type is the only dependent part, is what
 * mangling the type finds out; a query apart from it would walk every
 * form type() and the expressions do.  The second mangling sees none of
 * the candidates before it (a <template-param> it writes is not one
 * substituted), and both are taken back.
 */
bool ItaniumMangler::non_type_parameter_type(EntityIndex c, uint32_t i,
                                             QualifiedType declared)
{
    ItaniumEncoder::Mark before = enc.position();
    size_t shown = enc.hide_candidates();
    const char *refused_before = refused;
    alias_value_refused = false;
    if (type(declared)) {
        enc.show_candidates(shown);
        return true;
    }
    if (refused_before[0]) {
        enc.show_candidates(shown);
        return false;
    }
    const char *why = refused, *where = refused_in;
    refused = "";
    enc.rewind(before);
    uint64_t written = template_params_written;
    alias_value_trial = true;
    bool resolved = type(declared) && written == template_params_written;
    alias_value_trial = false;
    enc.rewind(before);
    enc.show_candidates(shown);
    if (alias_value_refused && !resolved) {
        refused = why;
        refused_in = where;
        return false;
    }
    refused = "";
    return type(
        analysis.specialization_argument(analysis.declared_of(c), i, 0));
}

/*
 * <template-args> of a template's specialization c.  [abi:mangle.template-arg]:
 *
 *     <template-arg> ::= <expr-primary>
 *
 * a non-type argument's value; [abi:expressions]:
 *
 *     <expr-primary> ::= L <type> <value number> E
 *
 * its parameter's type, then the value, n before a negative one's
 * magnitude; a bool's 0 or 1.
 */
bool ItaniumMangler::template_args(EntityIndex c, EntityIndex function,
                                   bool pack_brackets, uint32_t limit,
                                   bool close)
{
    enc.write(Terminal::ITemplateArgs);
    uint32_t count =
        analysis.specialization_argument_count(analysis.declared_of(c));
    common::keep_min(count, limit);
    for (uint32_t i = 0; i < count; i++) {
        uint32_t pack =
            analysis.specialization_pack(analysis.declared_of(c), i);
        /* [impl.clang]: a function template's non-type parameter of a
           dependent type is mangled as "Tn", its type, then the argument
           (a later revision of [abi:mangle.template-arg] than the one
           quoted here); its type in the template's own terms (T_), as
           clang 17 and later mangle it */
        QualifiedType declared;
        bool is_pack = false;
        QualifiedType value_type;
        if (function && pack &&
            analysis.template_parameter_kind(
                analysis.template_name_of(function), i, is_pack, value_type) ==
                SemanticAnalysis::TemplateParameterFormKind::Value) {
            /* [impl.clang]: a non-type parameter pack's template-param-decl,
               "Tp" "Tn" and its type (a later revision of
               [abi:mangle.template-arg] than the one quoted here), when the
               pack is empty or its type depends on a template parameter:
               the type is then not deduced from the arguments */
            if (pack == 1 ||
                analysis.dependent_parameter_type(
                    analysis.template_name_of(function), i, declared)) {
                enc.write(Terminal::TpPackParameterDecl);
                enc.write(Terminal::TnNonTypeParameterDecl);
                ScopedValue<const char *> in_type(
                    mangling_part, "a non-type template parameter's type");
                if (!type(value_type))
                    return false;
            }
        } else if (function &&
                   analysis.dependent_parameter_type(
                       analysis.template_name_of(function), i, declared)) {
            if (pack)
                return refuse("a non-type template parameter pack of a "
                              "dependent type");
            enc.write(Terminal::TnNonTypeParameterDecl);
            ScopedValue<const char *> in_type(
                mangling_part, "a non-type template parameter's type");
            ScopedValue<bool> no_this(in_argument_parameter_type, true);
            if (!non_type_parameter_type(c, i, declared))
                return false;
        }
        /* [impl.clang]: a type-parameter with a type-constraint, "Tk"
           and the concept's name before the argument (clang 17 and later,
           as Tn), with the concept's template arguments after the first
           (template<D<int>>: Tk1DIiE) */
        SyntaxRef q = 0;
        /* (a generic lambda's is in its closure type's lambda-sig) */
        if (function &&
            !analysis.entity_table[analysis.entity_table[function].enclosing]
                 .details()
                 .lambda)
            q = analysis.parameter_type_constraint(
                analysis.template_name_of(function), i);
        if (q) {
            /* (a pack's, empty or not: "Tp" before) */
            if (pack)
                enc.write(Terminal::TpPackParameterDecl);
            if (!constrained_parameter_decl(analysis.declared_of(function), q))
                return false;
        }
        bool inner_pack = false;
        if (function &&
            i < analysis.template_parameter_count(
                    analysis.declared_of(function)) &&
            analysis.template_parameter_kind(
                analysis.template_name_of(function), i, inner_pack,
                value_type) ==
                SemanticAnalysis::TemplateParameterFormKind::Template) {
            Optional<sema::Declared> named;
            uint32_t own_parameter = 0;
            uint32_t element = 0;
            if (pack)
                element = 1;
            if ((!pack || pack > 1) && analysis.specialization_template_name(
                                           analysis.declared_of(c), i, named,
                                           own_parameter, element)) {
                Optional<sema::Declared> decl_parameter;
                if (own_parameter ||
                    !analysis.template_argument_declaration(
                        analysis.template_name_of(function), i,
                        analysis.template_name_of(analysis.index_of(named)),
                        decl_parameter))
                    return refuse("a template template argument that may need "
                                  "a template-param-decl");
                if (pack && decl_parameter)
                    return refuse("a pack of template template arguments with "
                                  "template-param-decls");
                if (decl_parameter)
                    template_template_param_decl(analysis.declared_of(
                        analysis.index_of(decl_parameter)));
            }
        }
        if (!pack) {
            if (!template_arg(c, i, 0))
                return false;
            continue;
        }
        /* [abi:mangle.template-arg]: a template parameter pack's
           arguments,

               <template-arg> ::= J <template-arg>* E
        */
        if (pack_brackets)
            enc.write(Terminal::JTemplateArgPack);
        for (uint32_t k = 1; k < pack; k++) {
            /* a template's own pack expanded (res<A...> in its own
               declaration): [abi:mangle.function-type]'s pack expansion of the
               parameter, <type> ::= Dp <type> */
            if (EntityIndex own = analysis.specialization_own_pack(
                    analysis.declared_of(c), i, k)) {
                /* a non-type pack: the expansion of the parameter as an expression
                   (sp), in a template argument (X ... E) */
                if (analysis.entity_table[own].kind == Entity::Kind::None) {
                    enc.write(Terminal::XTemplateArgExpression);
                    enc.write(Terminal::SpPackExpansionExpression);
                    template_param(analysis.entity_table[own].value);
                    enc.write(Terminal::EEnd);
                    continue;
                }
                /* a pattern written as a type-id (tup<T&&...>): the pack
                   expansion of its type, Dp <type> (collect_written_bindings) */
                if (analysis.entity_table[own].kind ==
                    Entity::Kind::DependentWritten) {
                    const Entity &w = analysis.entity_table[own];
                    auto pattern =
                        SyntaxRef(NodeIndex(static_cast<uint32_t>(w.value)));
                    if (!pattern.is(SyntaxKind::TypeId)) {
                        /* an expression's (A<f(Ts)()...>): X sp
                           <expression> E */
                        ScopedValue<uint32_t> first(written_first,
                                                    w.first_member);
                        ScopedValue<uint32_t> bound(written_count,
                                                    w.member_count);
                        ScopedValue<uint32_t> in_value(
                            dependent_value_depth, dependent_value_depth + 1);
                        enc.write(Terminal::XTemplateArgExpression);
                        enc.write(Terminal::SpPackExpansionExpression);
                        if (!expression_of_written(pattern))
                            return false;
                        enc.write(Terminal::EEnd);
                        continue;
                    }
                    bool found = false;
                    for (uint32_t b = 0; b < w.member_count && !found; b++) {
                        const auto &x =
                            analysis.written_bindings[w.first_member + b];
                        if (x.identifier || x.cast != w.value)
                            continue;
                        if (!type(x.type))
                            return false;
                        found = true;
                    }
                    if (!found)
                        return false;
                    continue;
                }
                /* a template template-parameter pack's: Dp, then the
                   <template-template-param> */
                if (analysis.entity_table[own].kind ==
                    Entity::Kind::TemplateEntity) {
                    enc.write(Terminal::DpPackExpansion);
                    auto position =
                        static_cast<uint32_t>(analysis.entity_table[own].value);
                    if (!template_template_arg(analysis.declared_of(own),
                                               position + 1))
                        return false;
                    continue;
                }
                if (analysis.entity_table[own].kind !=
                    Entity::Kind::TypedefName)
                    return false;
                if (!own_pack_expansion(analysis.entity_table[own].type))
                    return false;
                continue;
            }
            if (!template_arg(c, i, k))
                return false;
        }
        if (pack_brackets)
            enc.write(Terminal::EEnd);
    }
    if (close)
        enc.write(Terminal::EEnd);
    return true;
}

/* [impl.clang] a type-parameter with a type-constraint q of template t's:
   Tk, the concept's name and the constraint's template arguments (Tk1C for
   C<> too) */
bool ItaniumMangler::constrained_parameter_decl(sema::Declared t, SyntaxRef q)
{
    /* (the type-constraint's concept-name, then its <, arguments and >
       when there are any) */
    TypeConstraintNamed named = q.type_constraint().named();
    if (!named || !named.concept_name().is_identifier())
        return false;
    enc.write(Terminal::TkConstrainedParameterDecl);
    return type_constraint(t, q);
}

/*
 * [abi:mangle.function-type]'s <type> ::= Dp <type> of a template's own
 * pack, a candidate after its pattern ([abi:mangling-compression])
 */
bool ItaniumMangler::own_pack_expansion(QualifiedType pattern)
{
    for (size_t i = 0; i < enc.candidate_count(); i++) {
        const Candidate &c = enc.candidate_at(i);
        if (c.scope || c.member_class)
            continue;
        bool same = false;
        if (c.expansion)
            same = same_candidate(c.type, pattern);
        else if (!c.type.cv() && c.type.unqualified() &&
                 record(c.type).kind == Type::Kind::PackExpansion)
            same = same_candidate(record(c.type).operand, pattern);
        if (same) {
            enc.substitution(i);
            return true;
        }
    }
    enc.write(Terminal::DpPackExpansion);
    if (!type(pattern))
        return false;
    Candidate c;
    c.type = pattern;
    c.expansion = true;
    enc.add_candidate(c);
    return true;
}

/*
 * A template as a template argument ([abi:mangle.template-arg]):
 *
 *     <template-arg> ::= <type>
 *
 * [impl.clang] the template's name (<unscoped-name>, or a <nested-name> of
 * its namespace), a candidate as a template prefix is; seen before, its
 * <substitution>.  In a template's own declaration a template
 * template-parameter, its <template-param>, a candidate too.
 */
bool ItaniumMangler::template_template_arg(sema::Declared t, uint32_t parameter)
{
    if (substitution(analysis.declared_of(t)))
        return true;
    Candidate x;
    x.scope = t;
    if (parameter) {
        template_param(parameter - 1);
        enc.add_candidate(x);
        return true;
    }
    const Entities &table = analysis.entity_table;
    const sema::Scope scope = table[t].enclosing;
    if (!scope.is_global() && !is_std(scope)) {
        /* a member template of a class (a class template
           specialization's alias template: LLVM's
           WrapperFunction<Sig>::ResultSerializer), clang's
           N <prefix of the class> <unqualified-name> E as well */
        if (table[scope].kind != Entity::Kind::NamespaceEntity &&
            table[scope].kind != Entity::Kind::ClassType)
            return false;
        enc.write(Terminal::NNestedName);
        if (!prefix(scope) || !unqualified_name(analysis.declared_of(t)))
            return false;
        enc.write(Terminal::EEnd);
    } else if (!unscoped_name(analysis.declared_of(t))) {
        return false;
    }
    enc.add_candidate(x);
    return true;
}

/* a value-dependent expression (dependent_value_entity), as written with the
   names bound in it: the <expression>, or [abi:mangle.template-arg] as an
   argument, X <expression> E */
bool ItaniumMangler::dependent_value(sema::Declared d, bool argument)
{
    ScopedValue<uint32_t> in_value(dependent_value_depth,
                                   dependent_value_depth + argument);
    ScopedValue<EntityIndex> in_entity(dependent_value_in_progress, d);
    /* a literal: its <expr-primary>, an argument as it is */
    if (uint64_t literal = analysis.entity_table[d].value)
        return expression_of_written(SyntaxElement::from_token(
            TokenIndex(static_cast<uint32_t>(literal))));
    const struct Type &w = record(analysis.entity_table[d].type);
    if (w.kind != Type::Kind::Dependent ||
        analysis.entity_table[w.entity].kind != Entity::Kind::DependentWritten)
        return false;
    auto n = SyntaxRef(NodeIndex(
        static_cast<uint32_t>(analysis.entity_table[w.entity].value)));
    ScopedValue<uint32_t> first(written_first,
                                analysis.entity_table[w.entity].first_member);
    ScopedValue<uint32_t> count(written_count,
                                analysis.entity_table[w.entity].member_count);
    /* a pack expansion whose pattern is a type: <type>, Dp */
    if (argument && n.is(SyntaxKind::TypeId)) {
        QualifiedType pattern;
        if (recorded_type(n, pattern) &&
            record(pattern).kind == Type::Kind::PackExpansion)
            return type(pattern);
    }
    if (!argument)
        return expression_of_written(n);
    enc.write(Terminal::XTemplateArgExpression);
    bool done = expression_of_written(n);
    enc.write(Terminal::EEnd);
    return done;
}

/* [temp.type]/2: whether a canonical initializer is its type's zero
   value, which clang leaves out at the end of a braced list */
bool ItaniumMangler::zero_object_value(SemanticIndex node) const
{
    const SemanticNode &x = analysis.semantics[node];
    if (x.kind == SemanticNode::Kind::Constant)
        return !x.value;
    if (x.kind != SemanticNode::Kind::InitializerList)
        return false;
    if (x.as<SemanticNode::Kind::InitializerList>().union_member()) {
        /* a union: zero only with its first member active */
        EntityIndex c = analysis.type_table[x.type.unqualified()].entity;
        uint32_t i = analysis.entity_table[c].first_member;
        while (!analysis.initializer_member(
            analysis.field_of(analysis.class_members[i])))
            i++;
        if (analysis.class_members[i] !=
            x.as<SemanticNode::Kind::InitializerList>().union_member())
            return false;
    }
    NodeList items = analysis.semantics.nodes(
        x.as<SemanticNode::Kind::InitializerList>().elements_first());
    for (uint32_t i = 0;
         i < x.as<SemanticNode::Kind::InitializerList>().elements_count(); i++)
        if (!zero_object_value(items[i]))
            return false;
    return true;
}

/* the subobjects of a class or array value in order: a class's direct base
   classes, then its members; an empty base, which has no initializer (node
   0), is an element too ([impl.clang]: it is written, tl <type> E, unless
   only zero values follow) */
void ItaniumMangler::parameter_object_elements(
    QualifiedType t, NodeList items, uint32_t count,
    OwnedArray<ObjectElement> &elements)
{
    const struct Type r = record(t);
    if (r.kind != Type::Kind::ClassType) {
        for (uint32_t i = 0; i < count; i++)
            elements.append(ObjectElement{.type = r.operand, .node = items[i]});
        return;
    }
    const Entity &c = analysis.entity_table[r.entity];
    uint32_t item = 0, member = 0;
    const sema::Class walked_class = analysis.class_of(r.entity);
    for (sema::Base base_index : walked_class.bases()) {
        const Entity &base = analysis.entity_table[base_index];
        if (base.field == UINT32_MAX) {
            elements.append(ObjectElement{.type = base.type, .node = 0});
            continue;
        }
        elements.append(ObjectElement{.type = base.type, .node = items[item]});
        item++;
        member++;
    }
    while (item < count) {
        while (!analysis.initializer_member(
            analysis.field_of(analysis.class_members[c.first_member + member])))
            member++;
        elements.append(ObjectElement{
            .type = analysis
                        .entity_table[analysis.class_members[c.first_member +
                                                             member]]
                        .type,
            .node = items[item]});
        item++;
        member++;
    }
}

/* [abi:expressions] a value of a template parameter object or of its
   subobject: tl <type> <braced-expression>* E for a class or array (a
   union's active member di <field source-name> <value>), else a literal
   or an address */
bool ItaniumMangler::parameter_object_value(QualifiedType t, SemanticIndex node)
{
    const SemanticNode x = analysis.semantics[node];
    if (x.kind == SemanticNode::Kind::InitializerList) {
        enc.write(Terminal::TlBracedCast);
        if (!type(QualifiedType::make(t.unqualified(), cv_none)))
            return false;
        NodeList items = analysis.semantics.nodes(
            x.as<SemanticNode::Kind::InitializerList>().elements_first());
        if (x.as<SemanticNode::Kind::InitializerList>().union_member()) {
            if (!zero_object_value(node)) {
                EntityIndex member =
                    x.as<SemanticNode::Kind::InitializerList>().union_member();
                enc.write(Terminal::DiDesignator);
                if (!source_name(analysis.entity_table[member].name) ||
                    !parameter_object_value(analysis.entity_table[member].type,
                                            items[0]))
                    return false;
            }
        } else {
            OwnedArray<ObjectElement> elements;
            parameter_object_elements(
                t, items,
                x.as<SemanticNode::Kind::InitializerList>().elements_count(),
                elements);
            size_t count = elements.size();
            while (count && (!elements[count - 1].node ||
                             zero_object_value(elements[count - 1].node)))
                count--;
            for (size_t i = 0; i < count; i++) {
                const ObjectElement e = elements[i];
                if (e.node) {
                    if (!parameter_object_value(e.type, e.node))
                        return false;
                    continue;
                }
                enc.write(Terminal::TlBracedCast);
                if (!type(QualifiedType::make(e.type.unqualified(), cv_none)))
                    return false;
                enc.write(Terminal::EEnd);
            }
        }
        enc.write(Terminal::EEnd);
        return true;
    }
    if (x.kind == SemanticNode::Kind::Address ||
        x.kind == SemanticNode::Kind::MemberPointer) {
        Optional<sema::Declared> named;
        if (x.kind == SemanticNode::Kind::MemberPointer) {
            named = analysis.declared_or_none(
                x.as<SemanticNode::Kind::MemberPointer>().member());
        } else {
            const SemanticNode &operand =
                analysis
                    .semantics[x.as<SemanticNode::Kind::Address>().operand()];
            if (operand.kind != SemanticNode::Kind::Entity)
                return refuse("a template parameter object's address of this "
                              "kind");
            named = analysis.declared_or_none(
                operand.as<SemanticNode::Kind::Entity>().entity());
        }
        enc.write(ItaniumOperator::AdAddressOf);
        return expr_primary_external(
            analysis.declared_of(analysis.index_of(named)));
    }
    if (x.kind != SemanticNode::Kind::Constant)
        return refuse("a template parameter object's value of this kind");
    QualifiedType unqualified = QualifiedType::make(t.unqualified(), cv_none);
    const struct Type r = record(unqualified);
    if (r.kind == Type::Kind::Pointer || r.kind == Type::Kind::PointerToMember)
        return expr_primary_value(unqualified, false, x.value);
    if (r.kind == Type::Kind::Fundamental &&
        fundamental_type_is_floating(r.fundamental)) {
        /* [abi:mangling.literal]: a floating literal is its bytes in hex,
           high-order first */
        if (r.fundamental != FundamentalType::Float &&
            r.fundamental != FundamentalType::Double)
            return refuse("a floating value in a template parameter object");
        enc.write(Terminal::LExprPrimary);
        if (!type(unqualified))
            return false;
        if (r.fundamental == FundamentalType::Float)
            enc.hexadecimal(float_storage_bits(x.value), 8);
        else
            enc.hexadecimal(x.value, 16);
        enc.write(Terminal::EEnd);
        return true;
    }
    bool negative = analysis.signed_literal(unqualified) &&
                    static_cast<int64_t>(x.value) < 0;
    uint64_t magnitude = x.value;
    if (negative)
        magnitude = 0 - magnitude;
    return expr_primary_value(unqualified, negative, magnitude);
}

/* [abi:mangle.template-arg] <template-arg> ::= X <expression> E */
bool ItaniumMangler::parameter_object_arg(sema::Declared object)
{
    QualifiedType t = analysis.entity_table[object].type;
    SemanticIndex node = analysis.entity_table[object].definition;
    enc.write(Terminal::XTemplateArgExpression);
    if (!parameter_object_value(t, node))
        return false;
    enc.write(Terminal::EEnd);
    return true;
}

/* [impl.clang] _ZTA and the value as a template argument */
bool ItaniumMangler::template_parameter_object_name(sema::Declared object)
{
    enc.write(Terminal::UnderscoreZMangledName);
    enc.write(Terminal::TATemplateParameterObject);
    return parameter_object_arg(object);
}

/*
 * A dependent template-name as a template argument, T::template TT: as
 * clang 23 writes it [impl.clang], sr, the qualifier (a template-param, or
 * N <prefix> E for T::A::), the name; the whole a substitution candidate
 * of its own, after the qualifier's.
 */
bool ItaniumMangler::dependent_template_name_arg(TypeIndex member)
{
    const struct Type &r = record(QualifiedType::make(member, cv_none));
    if (r.kind != Type::Kind::Dependent ||
        analysis.entity_table[r.entity].kind != Entity::Kind::DependentMember)
        return refuse("a dependent template-name argument of another form");
    const Entity &m = analysis.entity_table[r.entity];
    if (substitution(analysis.declared_of(r.entity)))
        return true;
    enc.write(Terminal::SrUnresolvedScope);
    TypeIndex q = type_index_in(m.value);
    if (record(QualifiedType::make(q, cv_none)).kind ==
        Type::Kind::TemplateParameter) {
        if (!type(QualifiedType::make(q, cv_none)))
            return false;
    } else {
        enc.write(Terminal::NNestedName);
        if (!prefix_of_dependent_member(q))
            return false;
        enc.write(Terminal::EEnd);
    }
    if (!source_name(m.name))
        return false;
    add_candidate(analysis.declared_of(r.entity));
    return true;
}

bool ItaniumMangler::template_arg(EntityIndex c, uint32_t i, uint32_t element)
{
    if (template_arg_of(c, i, element))
        return true;
    return refuse("a template argument of a form it has no rule for");
}

bool ItaniumMangler::template_arg_of(EntityIndex c, uint32_t i,
                                     uint32_t element)
{
    QualifiedType arg_type;
    if (analysis.specialization_type_argument(analysis.declared_of(c), i,
                                              arg_type, element))
        return type(arg_type);
    uint64_t v = 0;
    bool negative = false;
    uint32_t parameter = 0;
    Optional<sema::Declared> named;
    if (analysis.specialization_template_name(analysis.declared_of(c), i, named,
                                              parameter, element))
        return template_template_arg(
            analysis.declared_of(analysis.index_of(named)), parameter);
    TypeIndex member{};
    if (analysis.specialization_dependent_template_name(analysis.declared_of(c),
                                                        i, member, element))
        return dependent_template_name_arg(member);
    bool reference = false;
    if (analysis.specialization_address(analysis.declared_of(c), i, named,
                                        reference, element)) {
        /* [abi:expressions]: an object or function,

               <expr-primary> ::= L _Z <encoding> E
               <expression> ::= <unary operator-name> <expression>

           its address (a pointer's argument) the second, ad
           ([abi:mangling-operator]'s & as a unary operator) before the
           first, as X <expression> E ([abi:mangle.template-arg]) */
        /* [impl.clang] an array's first element (int b[3] as an int*
           argument, [conv.array]): the address of the subobject, X ad so
           <element type> L _Z <encoding> E E E ([abi:expressions]' sub-object
           expression, offset 0 left out) */
        QualifiedType object_type = analysis.entity_table[named].type;
        const struct Type &object = record(object_type);
        QualifiedType argument_type = analysis.specialization_argument(
            analysis.declared_of(c), i, element);
        const struct Type &parameter_type = record(argument_type);
        bool element_of =
            !reference && object.kind == Type::Kind::Array &&
            parameter_type.kind == Type::Kind::Pointer &&
            (record(parameter_type.operand).kind != Type::Kind::Array ||
             parameter_type.operand.unqualified() ==
                 object.operand.unqualified());
        /* [impl.clang] a function template's argument converted to its
           parameter's type ([conv.qual], [conv.fctptr]): the conversion,
           X cv <type> <expression> E; a class template's is written
           without it */
        bool converted =
            !element_of && parameter_type.operand != object_type &&
            analysis.entity_table[c].kind == Entity::Kind::Function;
        if (converted) {
            enc.write(Terminal::XTemplateArgExpression);
            enc.write(Terminal::CvCast);
            if (!type(argument_type))
                return false;
        } else if (!reference) {
            enc.write(Terminal::XTemplateArgExpression);
        }
        if (!reference)
            enc.write(ItaniumOperator::AdAddressOf);
        if (element_of) {
            enc.write(Terminal::SoSubobject);
            if (!type(parameter_type.operand))
                return false;
        }
        if (!expr_primary_external(
                analysis.declared_of(analysis.index_of(named))))
            return false;
        if (element_of)
            enc.write(Terminal::EEnd);
        if (converted || !reference)
            enc.write(Terminal::EEnd);
        return true;
    }
    if (analysis.specialization_parameter_object(analysis.declared_of(c), i,
                                                 named, element))
        return parameter_object_arg(
            analysis.declared_of(analysis.index_of(named)));
    if (analysis.specialization_dependent_value(analysis.declared_of(c), i,
                                                element))
        return dependent_value(
            analysis.declared_of(analysis.specialization_entity(
                analysis.declared_of(c), i, element)),
            true);
    if (!analysis.specialization_value(analysis.declared_of(c), i, v, negative,
                                       parameter, element))
        return type(analysis.specialization_argument(analysis.declared_of(c), i,
                                                     element));
    if (parameter) {
        /* [abi:mangle.template-arg]: a parameter's name, as an
           expression:

               <template-arg> ::= X <expression> E
        */
        enc.write(Terminal::XTemplateArgExpression);
        /* (in a requires-clause, the constraint's own parameter keeps its
           level: TL) */
        Optional<sema::Declared> own = {};
        if (leveled_template)
            own = analysis.constraint_own_value_parameter(
                analysis.template_name_of(leveled_template), parameter - 1);
        if (own) {
            if (!template_param_of_constraint(leveled_template, own.value()))
                return false;
        } else {
            template_param(parameter - 1);
        }
        enc.write(Terminal::EEnd);
        return true;
    }
    QualifiedType of =
        analysis.specialization_argument(analysis.declared_of(c), i, element);
    if (record(of).kind == Type::Kind::PointerToMember && v) {
        /* [abi:mangle.template-arg] a pointer to member &C::m (its value
           the member, member_pointer_argument): the address of the
           member's external name, X ad L _Z <encoding> E E; a null one is
           the <expr-primary> below, L <type> 0 E */
        enc.write(Terminal::XTemplateArgExpression);
        enc.write(ItaniumOperator::AdAddressOf);
        if (!expr_primary_external(analysis.declared_of_field(v)))
            return false;
        enc.write(Terminal::EEnd);
        return true;
    }
    if (!expr_primary_value(of, negative, v))
        return false;
    return true;
}

} // namespace cplusplus

namespace cplusplus
{

/* [impl.clang] the template-param-decl of a template template-parameter
   whose parameters are types (a later revision of [abi:mangle.template-arg]
   than the one quoted here): Tt, Ty for each parameter (Tp before a
   pack's), E */
void ItaniumMangler::template_template_param_decl(sema::Declared parameter)
{
    enc.write(Terminal::TtTemplateParameterDecl);
    uint32_t count = analysis.template_parameter_count(parameter);
    for (uint32_t k = 0; k < count; k++) {
        bool pack = false;
        QualifiedType value_type;
        analysis.template_parameter_kind(analysis.template_name_of(parameter),
                                         k, pack, value_type);
        if (pack)
            enc.write(Terminal::TpPackParameterDecl);
        enc.write(Terminal::TyTypeParameterDecl);
    }
    enc.write(Terminal::EEnd);
}

} // namespace cplusplus
