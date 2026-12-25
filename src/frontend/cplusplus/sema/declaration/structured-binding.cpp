/*
 * structured-binding.cpp: [dcl.struct.bind] Structured binding declarations,
 * the third alternative of [dcl.pre]/1's
 *
 *     simple-declaration:
 *         attribute-specifier-seq_opt decl-specifier-seq ref-qualifier_opt [ identifier-list ] initializer ;
 *
 * and of [stmt.iter]'s
 *
 *     for-range-declaration:
 *         attribute-specifier-seq_opt decl-specifier-seq ref-qualifier_opt [ identifier-list ]
 *
 * with [cpp.pre]'s
 *
 *     identifier-list:
 *         identifier
 *         identifier-list , identifier
 *
 * [dcl.struct.bind]/1: "A structured binding declaration introduces the
 * identifiers v0, v1, v2, ... of the identifier-list as names
 * ([basic.scope.declarative]) of structured bindings."  Which
 * decl-specifiers it may have is a semantic rule, [dcl.pre]/8: "If the
 * decl-specifier-seq contains any decl-specifier other than static,
 * thread_local, auto ([dcl.spec.auto]), or cv-qualifiers, the program is
 * ill-formed."
 *
 * Analysed: the variable e (/1), for each of /3 (arrays), /4 (tuple-like
 * types: std::tuple_size, get<i> found in E's associated namespaces,
 * std::tuple_element) and /5 (classes); a structured binding named
 * (structured_binding_use).  e of static storage duration (static, or at
 * namespace scope) for /3 with a ref-qualifier and /5 of E's own public
 * members.
 *
 * Not analysed: thread_local; with static storage duration an array copied
 * (/1), /4, and /5's members of a base or not public; /4's member get (a
 * member template, [temp.mem]) and a get only a hidden friend declares; a
 * structured binding of automatic storage duration named in a
 * lambda-expression ([expr.prim.lambda.capture]); /5's classes with
 * anonymous union members or virtual bases; C++26's constexpr.
 */
#include <array>
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/class.h"

namespace cplusplus
{

/* /5's members: the non-static data members, not a base subobject or an
   unnamed bit-field (which is not a member, [class.bit]/2) */
static bool binding_data_member(const Entity &m)
{
    return !m.base_subobject && !(m.bit_field && !m.name);
}

/* /3: element i of the array object, "*(e + i)" by built-in [expr.sub]:
   object becomes the element */
AnalysisResult SemanticAnalysis::array_element(SyntaxRef n, TokenIndex at,
                                               ExpressionMeaning &object,
                                               uint64_t i)
{
    ExpressionMeaning index = integer_constant(size_fundamental_type(), i, at);
    ExpressionMeaning sum;
    AnalysisResult r =
        builtin_binary(n, at, PreprocessingOpOrPunc::Plus, object, index, sum);
    if (r == AnalysisResult::WellFormed)
        r = indirection_of(n, at, SyntaxElement(), sum);
    object = sum;
    return r;
}

/* [dcl.struct.bind]/1: the variable e the bindings' declaration introduces,
   initialized from the initializer */
AnalysisResult SemanticAnalysis::binding_variable(SyntaxRef n,
                                                  ExpressionMeaning &m,
                                                  QualifiedType type,
                                                  bool named, InitForm form,
                                                  Optional<sema::Declared> &v)
{
    v = new_variable(0, current_scope);
    entity_table[v].defined = true;
    entity_table[v].automatic = binding_storage == Entity::Linkage::None;
    if (current_scope.namespace_scope())
        entity_table[v].linkage_of_name = binding_storage;
    InitializedValue value;
    AnalysisResult r = AnalysisResult::WellFormed;
    uint32_t constrained = 0;
    contains_placeholder(type, none_value, constrained);
    if (constrained)
        return ill_formed(n,
                          "the decl-specifier-seq of a structured binding "
                          "declaration contains only auto, not a "
                          "type-constraint",
                          "dcl.struct.bind");
    if (contains_placeholder(type)) {
        ScopedValue<QualifiedType> deduced(declaration_deduced,
                                           QualifiedType());
        r = deduced_initialization(n, m, named, form, variable_of(index_of(v)),
                                   type, value);
    } else {
        entity_table[v].type = type;
        r = initialize_with(n, m, type, form).into(value);
    }
    if (r != AnalysisResult::WellFormed)
        return r;
    entity_table[v].definition = value.node;
    if (function_state.active) {
        block_variables.append(v.value());
    } else {
        /* of namespace scope: lowering defines it, the dump claims its
           symbol (no name to claim a type for) */
        DefinitionRecord d;
        d.declaration = current_declaration;
        d.entity = index_of(v);
        definitions.append(d);
        declare_name(n, v.value(), 0, entity_table[v].type, false);
    }
    return AnalysisResult::WellFormed;
}

/*
 * [dcl.struct.bind]/1: "If the assignment-expression in the initializer has
 * array type A and no ref-qualifier is present, e is defined by
 *
 *     attribute-specifier-seq_opt S cv A e ;
 *
 * and each element is copy-initialized or direct-initialized from the
 * corresponding element of the assignment-expression as specified by the
 * form of the initializer."  The array m is evaluated once: an unnamed
 * reference bound to it, whose elements initialize e's.
 */
AnalysisResult
SemanticAnalysis::array_binding_object(SyntaxRef n, TokenIndex at,
                                       ExpressionMeaning &m, const Specified &s,
                                       bool direct, Optional<sema::Declared> &e)
{
    Optional<sema::Declared> from;
    /* (automatic only: structured_binding_declaration) */
    VTRY(r, binding_variable(n, m, reference_to(placeholder_type(false), true),
                             false, InitForm::Copy, from));
    QualifiedType array = add_cv(
        QualifiedType::make(m.type.unqualified(), m.type.cv()), s.type.cv());
    const struct Type a = type_table[array.unqualified()];
    QualifiedType element = a.operand;
    OwnedArray<SemanticIndex> elements;
    for (uint64_t i = 0; i < a.bound; i++) {
        ExpressionMeaning x;
        r = named_entity(at, from.value(), x, false);
        if (r == AnalysisResult::WellFormed)
            r = array_element(n, at, x, i);
        InitializedValue value;
        if (r != AnalysisResult::WellFormed)
            return r;
        VTRY_SET(r, initialize_with(n, x, element,
                                    initialization_form(direct, false))
                        .into(value));
        elements.append(value.node);
    }
    ExpressionMeaning list;
    list.type = array;
    list.category = ValueCategory::Prvalue;
    list.evaluation = Constness::NotConstant;
    list.node = expression_node(SemanticNode::Kind::InitializerList, list, at);
    semantics.set_list(list.node, {elements.data(), elements.size()});
    e = make_automatic_variable(current_scope, 0, array);
    entity_table[e].definition = list.node;
    block_variables.append(e.value());
    return AnalysisResult::WellFormed;
}

/* std::NAME, found as [namespace.qual] finds it (in an inline namespace
   of std too) */
AnalysisResult SemanticAnalysis::std_class_template(SyntaxRef n,
                                                    const char *name,
                                                    TemplateRef &template_index)
{
    template_index = 0;
    const Optional<sema::Scope> std_ = std_scope();
    if (!std_)
        return AnalysisResult::WellFormed;
    LookupResult found = lookup_in_namespace(
        std_.value(), tokens.files.identifiers.intern(name, strlen(name)) + 1,
        LookupFilter::Any);
    /* a class template's name is held with no entity of its own
       (unknown_entity); a name of a declaration analysis did not follow
       is none (tuple_size_of looks for those) */
    if (found.ambiguous)
        return not_supported_because(
            n, "namespace.qual",
            "an ambiguous std name for the tuple-like protocol");
    Optional<sema::Declared> held = found.entity;
    if (found.unknown)
        held = found.unknown_entity;
    if (held)
        template_index = class_template_of(held);
    return AnalysisResult::WellFormed;
}

/* /4: get<i> and std::tuple_element<i, E>'s argument i, "an index
   prvalue of type std::size_t", for the first parameter of the template
   (a non-type one of integral type) */
AnalysisResult SemanticAnalysis::index_argument(SyntaxRef n,
                                                TemplateRef template_index,
                                                uint32_t i,
                                                TemplateArgument &out)
{
    const FunctionTemplate ft = function_templates[template_index];
    if (!ft.parameter_count)
        return not_supported_because(n, "dcl.struct.bind",
                                     "a std trait template with no parameters");
    Optional<sema::Declared> p =
        template_parameter_entities[ft.first_parameter];
    const Entity &x = entity_table[p];
    if (x.kind == Entity::Kind::TypedefName ||
        x.kind == Entity::Kind::TemplateEntity ||
        template_parameter_is_pack(ft.first_parameter) ||
        depends_on_template_parameter(x.type) || !is_integral(x.type))
        return not_supported_because(
            n, "dcl.struct.bind",
            "a std trait whose index parameter is not a plain integer");
    out = TemplateArgument();
    out.kind = TemplateArgument::KindT::Value;
    out.type = QualifiedType::make(x.type.unqualified(), cv_none);
    out.value = i;
    return AnalysisResult::WellFormed;
}

/*
 * /4's std::tuple_size<E> and std::tuple_element<i, E> (indexed): the
 * member named member of the specialization, accessible, or 0 when the
 * template is not declared, the specialization is not complete or has no
 * such member
 */
AnalysisResult SemanticAnalysis::tuple_trait_member(
    SyntaxRef n, const char *trait, bool indexed, uint32_t i,
    QualifiedType type, const char *member, Optional<sema::Declared> &found)
{
    found = {};
    TemplateRef ct = 0;
    AnalysisResult r = std_class_template(n, trait, ct);
    if (r != AnalysisResult::WellFormed || !ct)
        return r;
    const FunctionTemplate ft = function_templates[ct];
    uint32_t count = 1;
    if (indexed)
        count = 2;
    if (ft.parameter_count != count ||
        entity_table[template_parameter_entities[ft.first_parameter + count -
                                                 1]]
                .kind != Entity::Kind::TypedefName)
        return not_supported_because(
            n, "dcl.struct.bind",
            "a std tuple trait with unexpected parameters");
    std::array<TemplateArgument, 2> a;
    if (indexed) {
        VTRY_SET(r, index_argument(n, ct, i, a[0]));
    }
    a[count - 1].type = type;
    Optional<sema::Declared> c;
    VTRY_SET(r, instantiate_class(n, ct, a.data(), count, c));
    require_complete(c);
    if (entity_table[c].kind != Entity::Kind::ClassType ||
        !entity_table[c].details().size)
        return AnalysisResult::WellFormed;
    bool ambiguous = false;
    found = class_member_lookup(
        c->to_class(),
        tokens.files.identifiers.intern(member, strlen(member)) + 1, ambiguous);
    if (ambiguous)
        return not_supported_because(
            n, "class.member.lookup",
            "an ambiguous member of a std trait specialization");
    if (found && !accessible(found.value()))
        return not_supported_because(
            n, "dcl.struct.bind",
            "an inaccessible member of a std trait specialization");
    return AnalysisResult::WellFormed;
}

/*
 * /4: "if the qualified-id std::tuple_size<E> names a complete class type
 * with a member named value, the expression std::tuple_size<E>::value
 * shall be a well-formed integral constant expression"
 */
AnalysisResult SemanticAnalysis::tuple_size_of(SyntaxRef n, QualifiedType type,
                                               bool &found, uint64_t &value)
{
    found = false;
    Optional<sema::Declared> v;
    VTRY(r, tuple_trait_member(n, "tuple_size", false, 0, type, "value", v));
    if (!v) {
        /* not complete, or no member value: a specialization of
           std::tuple_size analysis did not follow may give it one */
        uint32_t name = tokens.files.identifiers.intern("tuple_size", 10) + 1;
        for (const AnalysedDeclaration &d : declarations) {
            if (d.result == AnalysisResult::WellFormed)
                continue;
            for (TokenIndex t = d.node.first_token(); t < d.node.end_token();
                 t++)
                if (tokens[t].kind == TokenKind::Identifier &&
                    tokens.identifier(t) == name)
                    return not_supported_because(
                        n, "temp.expl.spec",
                        "a std trait specialization that was not analysed");
        }
        return AnalysisResult::WellFormed;
    }
    found = true;
    VTRY(defined, define_static_member(v.value()));
    const Entity &x = entity_table[v];
    if (x.kind != Entity::Kind::Variable || x.nonstatic_member ||
        !is_integral(x.type) || x.usable != Constness::Constant)
        return not_supported_because(
            n, "dcl.struct.bind",
            "a trait value that is no constant integral static member");
    value = x.value;
    return AnalysisResult::WellFormed;
}

/* /4: "the type Ti designated by std::tuple_element<i, E>::type" */
AnalysisResult SemanticAnalysis::tuple_element_of(SyntaxRef n, uint32_t i,
                                                  QualifiedType type,
                                                  QualifiedType &element)
{
    Optional<sema::Declared> t;
    VTRY(r, tuple_trait_member(n, "tuple_element", true, i, type, "type", t));
    if (!t || entity_table[t].kind != Entity::Kind::TypedefName ||
        depends_on_template_parameter(entity_table[t].type))
        return not_supported_because(
            n, "dcl.struct.bind", "a tuple_element with no usable type member");
    element = entity_table[t].type;
    return AnalysisResult::WellFormed;
}

/*
 * /4: "The unqualified-id get is looked up in the scope of E by class
 * member access lookup ([basic.lookup.classref]), and if that finds at
 * least one declaration that is a function template whose first template
 * parameter is a non-type parameter, the initializer is e.get<i>().
 * Otherwise, the initializer is get<i>(e), where get is looked up in the
 * associated namespaces ([basic.lookup.argdep]).  In either case, get<i> is
 * interpreted as a template-id. ... In either case, e is an lvalue if the
 * type of the entity e is an lvalue reference and an xvalue otherwise."
 * The function templates of the name are candidates with the explicit
 * template argument i ([temp.over]/1).
 */
AnalysisResult SemanticAnalysis::binding_get_call(SyntaxRef n, TokenIndex at,
                                                  uint32_t i, sema::Variable e,
                                                  QualifiedType type,
                                                  ExpressionMeaning &m)
{
    uint32_t name = tokens.files.identifiers.intern("get", 3) + 1;
    const sema::Class c = class_of(type);
    bool ambiguous = false;
    const Optional<sema::Declared> member =
        class_member_lookup(c, name, ambiguous);
    /* a member template ([temp.mem]): not analysed */
    if (ambiguous ||
        (member && entity_table[member.value()].kind != Entity::Kind::Function))
        return not_supported_because(
            n, "dcl.struct.bind",
            "a get member that is ambiguous or no function");
    /* /4: "if that finds at least one declaration that is a function
       template whose first template parameter is a non-type parameter, the
       initializer is e.get<i>()" (a member template beside a plain get):
       not analysed; others leave get<i>(e) */
    if (member) {
        OwnedArray<TemplateRef> templates;
        function_template_overloads(member_templates_of(member), templates);
        for (TemplateRef t : templates) {
            const FunctionTemplate &f = function_templates[t];
            if (f.parameter_count &&
                entity_table[template_parameter_entities[f.first_parameter]]
                        .kind == Entity::Kind::None)
                return not_supported_because(
                    n, "dcl.struct.bind",
                    "a member get template whose first parameter is a "
                    "non-type one (e.get<i>())");
        }
    }
    OwnedArray<QualifiedType> types;
    types.append(type);
    OwnedArray<sema::Class> classes;
    OwnedArray<sema::Scope> namespaces;
    if (!associated_namespaces(types, classes, namespaces))
        return not_supported_because(n, "basic.lookup.argdep",
                                     "get with unknown associated namespaces");
    /* the function templates of each associated namespace that has the
       name */
    OwnedArray<sema::Declared> held;
    for (sema::Scope s : namespaces) {
        const Optional<sema::Declared> x = s.bound(name);
        if (!x)
            continue;
        if (!function_template_of(x))
            return not_supported_because(n, "dcl.struct.bind",
                                         "a get that is no function template");
        held.append(x.value());
    }
    /* none: a hidden friend may declare it ([basic.lookup.argdep]/4.3) */
    if (held.empty())
        return not_supported_because(
            n, "dcl.struct.bind", "no get found by argument-dependent lookup");
    ExpressionMeaning object;
    VTRY(r, named_entity(at, e, object, false));
    if (type_table[entity_table[e].type.unqualified()].kind !=
        Type::Kind::LvalueReference) {
        object.category = ValueCategory::Xvalue;
        object.node =
            expression_node(SemanticNode::Kind::Entity, object, at, e.index());
    }
    OwnedArray<TemplateRef> group;
    for (sema::Declared h : held) {
        OwnedArray<TemplateRef> one;
        function_template_overloads(h, one);
        for (TemplateRef g : one) {
            bool listed = false;
            for (TemplateRef other : group)
                if (other == g)
                    listed = true;
            if (!listed)
                group.append(g);
        }
    }
    OwnedArray<OverloadCandidate> candidates;
    OwnedArray<uint32_t> first_arguments;
    OwnedArray<TemplateArgument> all;
    for (TemplateRef g : group) {
        OwnedArray<TemplateArgument> given;
        TemplateArgument index;
        /* [temp.arg]: a template whose first parameter is a type's or a
           template's takes no value argument and is no candidate (std::get
           by type, get<T>(pair)); another that is no integral one is not
           analysed */
        const FunctionTemplate f = function_templates[g];
        if (f.parameter_count) {
            Entity::Kind first =
                entity_table[template_parameter_entities[f.first_parameter]]
                    .kind;
            if (first == Entity::Kind::TypedefName ||
                first == Entity::Kind::TemplateEntity)
                continue;
        }
        VTRY_SET(r, index_argument(n, g, i, index));
        given.append(index);
        OwnedArray<TemplateRef> one;
        one.append(g);
        VTRY_SET(r, template_candidates(n, one, {&object, 1}, candidates,
                                        first_arguments, all, none_value,
                                        SyntaxRef(), given));
    }
    if (candidates.empty())
        return not_supported_because(n, "temp.over", "no candidate for get");
    OwnedArray<ExpressionMeaning> arguments;
    arguments.append(object);
    size_t chosen = 0;
    VTRY_SET(
        r, best_viable_function(n, candidates, none_value, arguments, chosen));
    const FunctionTemplate ft =
        function_templates[candidates[chosen].template_index];
    Optional<sema::Declared> specialization;
    VTRY_SET(r, instantiate(n, template_name_of(ft.entity),
                            &all[first_arguments[chosen]], ft.parameter_count,
                            specialization));
    return call_function(n, at, function_of(index_of(specialization)),
                         arguments, m);
}

/* /5: the number of non-static data members of class c and its bases */
uint32_t SemanticAnalysis::binding_member_count(sema::Class c) const
{
    Optional<sema::Class> cls = c.if_declared();
    if (!cls)
        return 0;
    uint32_t count = 0;
    for (sema::Field member : cls->members()) {
        const Entity &m = entity_table[member];
        if (binding_data_member(m))
            count++;
    }
    for (sema::Class base : cls->base_classes())
        count += binding_member_count(base);
    return count;
}

/*
 * /5: "all of E's non-static data members shall be direct members of E or
 * of the same base class of E, ... E shall not have an anonymous union
 * member": the class whose members they are
 */
AnalysisResult
SemanticAnalysis::binding_members_class(SyntaxRef n, sema::Class c,
                                        Optional<sema::Declared> &holder)
{
    require_complete(c);
    Optional<sema::Class> cls = c.if_declared();
    if (!cls || !cls->complete() || cls->has_virtual_bases())
        return not_supported_because(
            n, "dcl.struct.bind",
            "an incomplete class or one with virtual bases");
    uint32_t own = 0;
    for (sema::Field member_index : cls->members()) {
        const Entity &m = entity_table[member_index];
        if (!binding_data_member(m))
            continue;
        /* an anonymous union (or struct) member */
        if (!m.name)
            return not_supported_because(n, "dcl.struct.bind",
                                         "an anonymous union or struct member");
        own++;
    }
    Optional<sema::Class> with_members;
    for (sema::Class base : cls->base_classes()) {
        if (!binding_member_count(base))
            continue;
        if (own || with_members)
            return ill_formed(n,
                              "all of E's non-static data members shall be "
                              "direct members of E or of the same base "
                              "class of E",
                              "dcl.struct.bind");
        with_members = base;
    }
    if (with_members)
        return binding_members_class(n, with_members.value(), holder);
    holder = c;
    return AnalysisResult::WellFormed;
}

AnalysisResult SemanticAnalysis::structured_binding_declaration(
    SyntaxRef declaration, uint32_t first, const Specified &s,
    Optional<const ExpressionMeaning &> supplied)
{
    uint32_t i = first;
    bool reference = false, rvalue = false;
    if (first_element(declaration.elements(i))
            .is(PreprocessingOpOrPunc::Ampersand)) {
        reference = true;
        i++;
    } else if (first_element(declaration.elements(i))
                   .is(PreprocessingOpOrPunc::AmpersandAmpersand)) {
        reference = rvalue = true;
        i++;
    }
    if (i + 3 > declaration.size())
        return not_supported_because(declaration, "dcl.struct.bind",
                                     "a structured binding with too few parts");
    TokenIndex at = first_element(declaration.elements(i)).token();
    OwnedArray<TokenIndex> names;
    SyntaxElement list = first_element(declaration.elements(i + 1));
    if (list.is(PreprocessingOpOrPunc::RightBracket))
        return not_supported_because(declaration, "ext.clang",
                                     "a structured binding of no names");
    if (list.is_token()) {
        names.append(list.token());
    } else {
        for (SyntaxElement c : list.elements()) {
            if (c.is_token() && c.is_identifier())
                names.append(c.token());
        }
    }
    SyntaxElement init;
    if (!supplied) {
        if (i + 4 > declaration.size())
            return not_supported_because(
                declaration, "dcl.struct.bind",
                "a structured binding with no initializer");
        init = first_element(declaration.elements(i + 3));
    }
    /* [dcl.pre]/8: "If the decl-specifier-seq contains any decl-specifier
       other than static, thread_local, auto ([dcl.spec.auto]), or
       cv-qualifiers, the program is ill-formed." */
    /* (C++26's constexpr structured bindings, P2686R5: not analysed) */
    if (s.constexpr_)
        return not_supported_because(declaration, "dcl.struct.bind",
                                     "a constexpr structured binding");
    if (s.typedef_ || s.extern_ || s.inline_ || s.virtual_ || s.friend_ ||
        s.explicit_ || s.declares_class ||
        type_table[s.type.unqualified()].kind != Type::Kind::Placeholder ||
        s.type.unqualified() == placeholder_type(true).unqualified())
        return ill_formed(declaration,
                          "the decl-specifier-seq of a structured binding "
                          "declaration shall contain no decl-specifier other "
                          "than static, thread_local, auto, or "
                          "cv-qualifiers",
                          "dcl.pre");
    if (s.gnu_flags || s.aligned || s.section || s.abi_tag)
        return not_supported_because(declaration, "ext.gnu",
                                     "attributes on a structured binding");
    /* /1: "Let ... S consist of the storage-class-specifiers of the
       decl-specifier-seq (if any)": e's storage duration
       ([basic.stc.static]/1) and, at namespace scope, linkage
       ([basic.link]/3.2: internal for static, or "a non-template variable
       of non-volatile const-qualified type", unless extern or inline,
       which a structured binding declaration cannot have) */
    bool automatic = function_state.active && !s.static_;
    if (c_language && !automatic)
        return not_supported_because(
            declaration, "dcl.link",
            "a static or namespace-scope structured binding in C");
    ScopedValue<Entity::Linkage> storage(binding_storage,
                                         Entity::Linkage::None);
    if (!automatic)
        binding_storage = Entity::Linkage::External;
    if (!automatic &&
        (s.static_ || (s.type.cv() & (cv_const | cv_volatile)) == cv_const))
        binding_storage = Entity::Linkage::Internal;
    /* [basic.scope.pdecl]/10: "The point of declaration of a structured
       binding is immediately after the identifier-list of the structured
       binding declaration." */
    Optional<sema::Declared> first_binding;
    /* (the bindings are consecutive entities) */
    uint32_t first_number = 0;
    for (TokenIndex t : names) {
        uint32_t name = tokens.identifier(t);
        /* a name the scope (or a block's conflicting scope) declares
           already ([basic.scope.declarative]): clang's redefinition */
        const Optional<sema::Declared> conflicts =
            declared_or_none(entity_table[current_scope].conflicts);
        const Optional<sema::Declared> prior = current_scope.bound(name);
        /* [basic.scope.declarative]/4: "they shall all refer to the same
           entity, or all refer to functions and function templates": a
           name the identifier-list has twice (C++26's placeholder _,
           P2169, may be: not analysed) */
        if (prior && first_binding &&
            index_of(prior) >= index_of(first_binding) &&
            name != tokens.files.identifiers.intern("_", 1) + 1)
            return ill_formed_at_token(t,
                                       "declarations of the same name in a "
                                       "declarative region shall all refer "
                                       "to the same entity, or all to "
                                       "functions",
                                       "basic.scope.declarative");
        if (prior ||
            (conflicts && entity_table.find(index_of(conflicts), name)))
            return not_supported_because(
                declaration, "basic.scope.declarative",
                "a binding name already declared in the scope");
        const sema::StructuredBindingDeclaration b =
            new_structured_binding(name, current_scope);
        entity_table.bind(current_scope, name, b);
        if (!first_binding) {
            first_binding = b;
            first_number = index_of(first_binding).index();
        }
    }
    auto count = names.size();
    /* anything not analysed: the names are of what analysis did not
       follow */
    auto give_up = [&](AnalysisResult r) {
        if (r != AnalysisResult::WellFormed)
            for (uint32_t k = 0; k < count; k++) {
                entity_table[declared_numbered(first_number + k).value()].kind =
                    Entity::Kind::None;
                note_held(declared_numbered(first_number + k).value());
            }
        return r;
    };
    ExpressionMeaning m;
    bool named = false;
    InitForm form = InitForm::Copy;
    if (supplied) {
        m = supplied.value();
    } else {
        SyntaxElement clause;
        /* [dcl.pre]/8: "The initializer shall be of the form "=
           assignment-expression", of the form "{ assignment-expression }",
           or of the form "( assignment-expression )"" */
        if (!initializer_form(init, clause, form))
            return give_up(ill_formed(declaration,
                                      "the initializer of a structured "
                                      "binding declaration shall be of the "
                                      "form = E, { E }, or ( E )",
                                      "dcl.pre"));
        AnalysisResult r = expression(clause, m);
        if (r != AnalysisResult::WellFormed)
            return give_up(r);
        named = names_entity(clause);
    }
    /* "where the assignment-expression is of array or non-union class
       type" */
    const struct Type source = type_table[m.type.unqualified()];
    bool array = source.kind == Type::Kind::Array;
    if (!array) {
        if (source.kind != Type::Kind::ClassType &&
            source.kind != Type::Kind::Fundamental &&
            source.kind != Type::Kind::Pointer &&
            source.kind != Type::Kind::Enumeration)
            return give_up(not_supported_because(
                declaration, "dcl.struct.bind",
                "a structured binding of this kind of type"));
        if (source.kind == Type::Kind::ClassType &&
            entity_table[source.entity].kind != Entity::Kind::ClassType)
            return give_up(not_supported_because(
                declaration, "class.pre",
                "a structured binding of a class that was not analysed"));
        if (source.kind != Type::Kind::ClassType ||
            entity_table[source.entity].union_)
            return give_up(ill_formed(declaration,
                                      "the initializer of a structured "
                                      "binding declaration shall be of array "
                                      "or non-union class type",
                                      "dcl.pre"));
    }
    Optional<sema::Declared> e;
    AnalysisResult r = AnalysisResult::WellFormed;
    if (array && !reference) {
        /* (of static storage duration: the reference the elements are
           copied from would need a symbol) */
        if (!source.bound_known || !automatic)
            return give_up(not_supported_because(
                declaration, "dcl.struct.bind",
                "an array copy of unknown bound or static storage"));
        /* /3 (below), checked before the elements are copied */
        if (source.bound != count)
            return give_up(ill_formed(declaration,
                                      "the number of elements in the "
                                      "identifier-list shall be equal to the "
                                      "number of elements of E",
                                      "dcl.struct.bind"));
        r = array_binding_object(declaration, at, m, s, is_direct(form), e);
    } else {
        /* "Otherwise, e is defined as-if by
               attribute-specifier-seq_opt decl-specifier-seq
               ref-qualifier_opt e initializer ;" */
        QualifiedType type = s.type;
        if (reference)
            type = reference_to(type, rvalue);
        r = binding_variable(declaration, m, type, named, form, e);
    }
    if (r != AnalysisResult::WellFormed)
        return give_up(r);
    entity_table.set(entity_table[e], &EntityDetails::first_binding,
                     index_of(first_binding));
    entity_table.set(entity_table[e], &EntityDetails::binding_count, count);
    /* "The type of the id-expression e is called E." */
    QualifiedType type = entity_table[e].type;
    const struct Type &declared = type_table[type.unqualified()];
    if (declared.kind == Type::Kind::LvalueReference ||
        declared.kind == Type::Kind::RvalueReference)
        type = declared.operand;
    const struct Type object = type_table[type.unqualified()];
    for (uint32_t k = 0; k < count; k++) {
        entity_table.set(
            entity_table[declared_numbered(first_number + k).value()],
            &EntityDetails::binding_object, index_of(e));
        entity_table[declared_numbered(first_number + k).value()].field = k;
    }
    if (object.kind == Type::Kind::Array) {
        /* /3: "If E is an array type with element type T, the number of
           elements in the identifier-list shall be equal to the number of
           elements of E.  Each vi is the name of an lvalue that refers to
           the element i of the array and whose type is T; the referenced
           type is T." */
        if (!object.bound_known || object.bound != count)
            return give_up(ill_formed(declaration,
                                      "the number of elements in the "
                                      "identifier-list shall be equal to the "
                                      "number of elements of E",
                                      "dcl.struct.bind"));
    } else {
        bool tuple = false;
        uint64_t size = 0;
        r = tuple_size_of(declaration, type, tuple, size);
        if (r != AnalysisResult::WellFormed)
            return give_up(r);
        if (tuple) {
            /* (of static storage duration: r_i's symbols) */
            if (!automatic)
                return give_up(not_supported_because(
                    declaration, "dcl.struct.bind",
                    "a tuple-like binding of static storage"));
            if (size != count)
                return give_up(ill_formed(declaration,
                                          "the number of elements in the "
                                          "identifier-list shall be equal "
                                          "to the value of "
                                          "std::tuple_size<E>::value",
                                          "dcl.struct.bind"));
            /* /4: "Given the type Ti designated by std::tuple_element<i,
               E>::type and the type Ui designated by either Ti& or Ti&&,
               where Ui is an lvalue reference if the initializer is an
               lvalue and an rvalue reference otherwise, variables are
               introduced with unique names ri as follows:
                   S Ui ri = initializer ;
               Each vi is the name of an lvalue of type Ti that refers to
               the object bound to ri; the referenced type is Ti." */
            for (uint32_t k = 0; k < count; k++) {
                QualifiedType element;
                ExpressionMeaning call;
                r = tuple_element_of(declaration, k, type, element);
                if (r == AnalysisResult::WellFormed)
                    r = binding_get_call(declaration, names[k], k,
                                         variable_of(index_of(e)), type, call);
                Optional<sema::Declared> v;
                if (r == AnalysisResult::WellFormed)
                    r = binding_variable(
                        declaration, call,
                        reference_to(element,
                                     call.category != ValueCategory::Lvalue),
                        false, InitForm::Copy, v);
                if (r != AnalysisResult::WellFormed)
                    return give_up(r);
                entity_table.set(
                    entity_table[declared_numbered(first_number + k).value()],
                    &EntityDetails::binding_target, index_of(v));
                entity_table[declared_numbered(first_number + k).value()].type =
                    element;
            }
            return AnalysisResult::WellFormed;
        }
        /* /5: "Otherwise, ... the number of elements in the
           identifier-list shall be equal to the number of non-static data
           members of E.  Designating the non-static data members of E as
           m0, m1, m2, ... (in declaration order), each vi is the name of an
           lvalue that refers to the member mi of e and whose type is cv Ti,
           where Ti is the declared type of that member; the referenced
           type is cv Ti." */
        Optional<sema::Declared> holder;
        r = binding_members_class(declaration, class_of(object.entity), holder);
        if (r != AnalysisResult::WellFormed)
            return give_up(r);
        /* named outside the function it is declared in, a member is named
           as e.name in the context of the structured binding declaration
           (/5), not where it is used: only public members of E itself */
        if (!automatic && index_of(holder) != object.entity)
            return give_up(not_supported_because(
                declaration, "dcl.struct.bind",
                "static bindings of members of a base class"));
        uint32_t k = 0;
        const sema::Class held_class = class_of(holder.value());
        for (sema::Field x : held_class.members()) {
            if (!binding_data_member(entity_table[x]))
                continue;
            if (!automatic && entity_table[x].access != Access::Public)
                return give_up(not_supported_because(
                    declaration, "dcl.struct.bind",
                    "static bindings of non-public members"));
            if (k < count)
                entity_table.set(
                    entity_table[declared_numbered(first_number + k).value()],
                    &EntityDetails::binding_target, x);
            k++;
        }
        if (k != count)
            return give_up(ill_formed(declaration,
                                      "the number of elements in the "
                                      "identifier-list shall be equal to the "
                                      "number of non-static data members of "
                                      "E",
                                      "dcl.struct.bind"));
    }
    /* each binding's referenced type, the type of what it names (/5: "well-formed
       when named as e.name in the context of the structured binding") */
    for (uint32_t k = 0; k < count; k++) {
        const sema::Declared b = declared_numbered(first_number + k).value();
        ExpressionMeaning use;
        r = structured_binding_use(names[k], b, use);
        if (r != AnalysisResult::WellFormed)
            return give_up(r);
        const Optional<sema::Declared> member =
            declared_or_none(entity_table[b].details().binding_target);
        entity_table[b].type = use.type;
        if (member) {
            Type::Kind kind =
                type_table[entity_table[member.value()].type.unqualified()]
                    .kind;
            if (kind == Type::Kind::LvalueReference ||
                kind == Type::Kind::RvalueReference)
                entity_table[b].type = entity_table[member.value()].type;
        }
    }
    return AnalysisResult::WellFormed;
}

/*
 * [expr.prim.id.unqual]/2: "The expression is an lvalue if the entity is
 * a ... structured binding": the lvalue the binding b names, element i of
 * e (/3: built-in [expr.sub], *(e + i)), r_i (/4) or e.m_i (/5).
 */
AnalysisResult SemanticAnalysis::structured_binding_use(TokenIndex t,
                                                        sema::Declared b,
                                                        ExpressionMeaning &m)
{
    const Entity x = entity_table[b];
    /* /2: "If the initializer refers to one of the names introduced by
       the structured binding declaration, the program is ill-formed." */
    if (!x.details().binding_object)
        return ill_formed_at_token(t,
                                   "the initializer of a structured binding "
                                   "declaration shall not refer to one of the "
                                   "names it introduces",
                                   "dcl.struct.bind");
    /* named in a lambda-expression (or a local class) of the function it
       is declared in: the capture of a structured binding */
    sema::Scope s = scope_at(x.enclosing);
    while (!s.is_global() && entity_table[s].kind == Entity::Kind::BlockScope)
        s = entity_table[s].enclosing;
    if (entity_table[x.details().binding_object].automatic &&
        (!function_state.active || s != index_of(function_state.function))) {
        /* [expr.prim.lambda.capture]/4 (C++20): a structured binding is a
           local entity, captured as a variable of its type; in a local
           class's member function it is not odr-usable
           ([basic.def.odr]/10) */
        /* [basic.def.odr]/5: "A structured binding is odr-used if it
           appears as a potentially-evaluated expression"; /9: in a
           member function of a local class of the function it is
           declared in it is not odr-usable, so such a use is ill-formed */
        if (function_state.active && !current_lambda() && !unevaluated &&
            !s.is_global() && entity_table[s].kind == Entity::Kind::Function)
            return ill_formed_at_token(t,
                                       "if a local entity is odr-used in a "
                                       "declarative region in which it is "
                                       "not odr-usable, the program is "
                                       "ill-formed",
                                       "basic.def.odr");
        if (!function_state.active || !current_lambda())
            return not_supported_because(
                current_declaration, "basic.def.odr",
                "a use of a binding from another function");
        bool deferred = false, plain = false;
        VTRY(captured,
             captured_entity(t, variable_or_binding_of(b), m, deferred, plain));
        if (!plain) {
            m.entity = {};
            m.binding = declared_or_none(b);
            return AnalysisResult::WellFormed;
        }
    }
    AnalysisResult r = AnalysisResult::WellFormed;
    if (x.details().binding_target &&
        entity_table[x.details().binding_target].kind ==
            Entity::Kind::Variable &&
        !entity_table[x.details().binding_target].nonstatic_member) {
        r = named_entity(t, declared_of(x.details().binding_target), m, false);
    } else {
        r = named_entity(t, declared_of(x.details().binding_object), m, false);
        if (r == AnalysisResult::WellFormed && x.details().binding_target) {
            r = member_access(t, declared_of(x.details().binding_target), m);
        } else if (r == AnalysisResult::WellFormed) {
            r = array_element(current_declaration, t, m, x.field);
        }
    }
    if (r != AnalysisResult::WellFormed)
        return r;
    m.entity = {};
    m.binding = declared_or_none(b);
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus
