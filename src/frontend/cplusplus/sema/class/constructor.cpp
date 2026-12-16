/*
 * constructor.cpp: [class.ctor] Constructors and [class.dtor] Destructors:
 * their declarations in the member-specification, the constructor that
 * initializes an object ([over.match.ctor]), and a constructor's member
 * initializations ([class.base.init]).
 *
 * [class.ctor]/1: "A constructor is introduced by a declaration whose
 * declarator is a function declarator ([dcl.fct]) of the form
 *     ptr-declarator ( parameter-declaration-clause ) noexcept-specifier_opt attribute-specifier-seq_opt
 * where the ptr-declarator consists solely of an id-expression, an optional
 * attribute-specifier-seq, and optional surrounding parentheses, and the
 * id-expression has one of the following forms: (1.1) in a
 * member-declaration that belongs to the member-specification of a class or
 * class template but is not a friend declaration, the id-expression is the
 * injected-class-name of the immediately-enclosing entity or ..."
 *
 * [class.dtor]/1: "A prospective destructor is introduced by a declaration
 * whose declarator is a function declarator of the form
 *     ptr-declarator ( parameter-declaration-clause ) noexcept-specifier_opt attribute-specifier-seq_opt
 * where the ptr-declarator consists solely of an id-expression, an optional
 * attribute-specifier-seq, and optional surrounding parentheses, and the
 * id-expression has one of the following forms: (1.1) in a
 * member-declaration that belongs to the member-specification of a class or
 * class template but is not a friend declaration, the id-expression is
 * ~class-name and the class-name is the injected-class-name of the
 * immediately-enclosing entity".
 *
 * What analysis has: user-declared constructors and a destructor of a class
 * whose non-virtual bases and members they construct and destroy
 * ([class.base.init], [class.dtor]/13), explicit ones among them (not
 * defaulted); no defaulted, deleted, constexpr or virtual ones, no default
 * arguments, no delegating constructor.
 */
#include <algorithm>
#include "common/keep-extremum.h"

#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/* whether d, the declarator of a member-declaration without a
   decl-specifier-seq, is class-name ( ... ) or ~class-name ( ... ) */
bool SemanticAnalysis::declares_special_member(EntityIndex c,
                                               SyntaxElement d) const
{
    /* (the declarator-id and its parameters-and-qualifiers alone: no
       attributes, trailing-return-type or other wrapper) */
    DeclaratorParts parts(d);
    SyntaxElement head;
    /* [dcl.meaning]/6: (X)(int), (~X)(), its declarator-id parenthesized */
    if (d.is(SyntaxKind::NoptrDeclarator) && d.size() == 4 &&
        first_element(d.elements(0))
            .is(PreprocessingOpOrPunc::LeftParenthesis) &&
        first_element(d.elements(2))
            .is(PreprocessingOpOrPunc::RightParenthesis) &&
        first_element(d.elements(3)).is(SyntaxKind::ParametersAndQualifiers) &&
        (first_element(d.elements(1)).is_identifier() ||
         first_element(d.elements(1))
             .is(SyntaxKind::UnqualifiedId, SyntaxKind::SimpleTemplateId))) {
        head = first_element(d.elements(1));
    } else {
        if (!d.is_node() || parts.noptr != d.index() || d.size() != 2 ||
            !parts.parameters())
            return false;
        head = parts.unqualified();
    }
    if (head.is(SyntaxKind::UnqualifiedId)) {
        if (head.size() != 2 ||
            !first_element(head.elements()).is(PreprocessingOpOrPunc::Tilde))
            return false;
        head = last_element(head.elements());
    }
    /* (X<T>(int) in class X, until C++20) */
    if (head.is(SyntaxKind::SimpleTemplateId))
        head = first_element(head.elements());
    if (!head.is_token() || tokens[head.token()].kind != TokenKind::Identifier)
        return false;
    return tokens.identifier(head.token()) == entity_table[c].name;
}

/* whether the default argument is, all of it, class c's name and one
   parenthesized group: X(...), not X(...).m() */
/* whether e is a call f(...) of a member function of class c, of one
   declaration, already declared, whose type returns an lvalue reference to
   c (C &f(); C(const C &, C = f())) */
bool SemanticAnalysis::names_member_returning_reference(SyntaxElement e,
                                                        EntityIndex c)
{
    TokenIndex t = e.first_token();
    TokenIndex end = e.end_token();
    if (is_operator(tokens[t], PreprocessingOpOrPunc::Equal))
        t++;
    if (tokens[t].kind != TokenKind::Identifier)
        return false;
    EntityIndex f = entity_table.find(c, tokens.identifier(t));
    if (!f || entity_table[f].kind != Entity::Kind::Function ||
        entity_table[f].details().next_overload ||
        entity_table[f].details().member_templates)
        return false;
    const struct Type &ft = type_table[entity_table[f].type.unqualified()];
    if (ft.kind != Type::Kind::Function)
        return false;
    const struct Type &r = type_table[ft.operand.unqualified()];
    if (r.kind != Type::Kind::LvalueReference ||
        r.operand.unqualified() != entity_table[c].type.unqualified())
        return false;
    t++;
    if (!is_operator(tokens[t], PreprocessingOpOrPunc::LeftParenthesis))
        return false;
    uint32_t depth = 0;
    for (; t < end; t++) {
        if (is_operator(tokens[t], PreprocessingOpOrPunc::LeftParenthesis))
            depth++;
        else if (is_operator(tokens[t],
                             PreprocessingOpOrPunc::RightParenthesis) &&
                 !--depth)
            return t + 1 == end;
    }
    return false;
}

bool SemanticAnalysis::names_class_call(SyntaxElement e, EntityIndex c)
{
    TokenIndex t = e.first_token();
    TokenIndex end = e.end_token();
    auto is = [&](TokenIndex k, PreprocessingOpOrPunc op) {
        return tokens[k].kind == TokenKind::OperatorOrPunctuator &&
               preprocessing_op_or_punc_primary(tokens[k].op_or_punc) == op;
    };
    if (is(t, PreprocessingOpOrPunc::Equal))
        t++;
    if (tokens[t].kind != TokenKind::Identifier ||
        tokens.identifier(t) != entity_table[c].name)
        return false;
    t++;
    if (!is(t, PreprocessingOpOrPunc::LeftParenthesis))
        return false;
    int depth = 0;
    for (; t < end; t++) {
        if (is(t, PreprocessingOpOrPunc::LeftParenthesis))
            depth++;
        else if (is(t, PreprocessingOpOrPunc::RightParenthesis) && !--depth)
            return t + 1 == end;
    }
    return false;
}

/*
 * [temp.mem]/1: "A template can be declared within a class or class
 * template; such a template is called a member template."
 * [class.copy.ctor]/5: "A member function template is never instantiated to
 * produce such a constructor signature": a constructor template is never a
 * copy or move constructor; it is a
 * user-declared constructor ([dcl.init.aggr]/1.1, [class.default.ctor]/1:
 * no default constructor is implicitly declared).  Only a constructor
 * template of a class of namespace scope is known.  One defined in the
 * class is member_function_template's, as any other member function
 * template defined there; one only declared is not analysed beyond its
 * form, and a construction of the class, which would consider it
 * ([over.match.ctor]), is not analysed either (construct).
 */
AnalysisResult SemanticAnalysis::member_template_declaration(
    EntityIndex c, TemplateDeclaration n, Access access)
{
    if (n.size() != 2 || !n.template_head() ||
        first_element(n.elements(1)).is_token())
        return not_supported_because(n, "temp.mem",
                                     "a member template declaration without a "
                                     "template-head and a declaration");
    OwnedArray<SyntaxRef> parameters;
    if (!template_head_list(n.template_head(), parameters) ||
        parameters.empty())
        return not_supported_because(
            n, "temp.mem",
            "a member template with no analysable template-parameter-list");
    auto inner = first_element(n.elements(1));
    /* [temp.friend]/1: a friend template */
    if (inner.is(SyntaxKind::MemberDeclaration,
                 SyntaxKind::FunctionDefinition)) {
        uint32_t lead = leading_gnu_attributes(inner);
        if (lead < inner.size() && first_element(inner.elements(lead))
                                       .is(SyntaxKind::DeclSpecifierSeq))
            for (auto x : first_element(inner.elements(lead)).elements())
                if (x.is(StandardKeyword::Friend))
                    return friend_function_template(c, n, inner);
    }
    /* [temp.friend]/1: a friend member template of a class template,
       template<class T> template<T U> friend T A<T>::i():
       [impl.clang] such a friend "is not supported; turning off access
       control for" the granting class (-Wunsupported-friend) */
    if (inner.is(SyntaxKind::TemplateDeclaration) && inner.size() == 2 &&
        !first_element(inner.elements(1)).is_token() &&
        first_element(inner.elements(1)).is(SyntaxKind::MemberDeclaration)) {
        SyntaxRef innermost = first_element(inner.elements(1));
        uint32_t lead = leading_gnu_attributes(innermost);
        bool befriends = false;
        if (lead < innermost.size() && first_element(innermost.elements(lead))
                                           .is(SyntaxKind::DeclSpecifierSeq))
            for (auto x : first_element(innermost.elements(lead)).elements())
                if (x.is(StandardKeyword::Friend))
                    befriends = true;
        /* (the dependent member form, [temp.friend]/4: friend T A<T>::i();
           another is an error the paths below refuse) */
        /* (a function declared by an unqualified name is not that form; a
           friend class has no declarator) */
        DeclaratorParts parts = DeclaratorParts::of_declaration(innermost);
        if (befriends && !(parts.id && !parts.qualifier())) {
            entity_table[c].access_unchecked = true;
            if (entity_table[c].instantiation)
                entity_table[specialized_template(c)].access_unchecked = true;
            return AnalysisResult::WellFormed;
        }
    }
    /* [temp.mem]/2: a local class shall not have member templates; a nested
       class of a namespace-scope class may */
    EntityIndex top = entity_table[c].enclosing;
    while (top && entity_table[top].kind == Entity::Kind::ClassType)
        top = entity_table[top].enclosing;
    /* [temp.alias]/1: a member alias template, of a class of namespace
       scope: an alias template declared in the class's scope */
    if (inner.is(SyntaxKind::AliasDeclaration) && is_namespace(top)) {
        ScopedValue saved(current_scope, c);
        return alias_template_definition(n, inner);
    }
    /* [temp.class]/1: a member class template (template<...> struct X
       { ... };), a class template declared in the class's scope */
    if (inner.is(SyntaxKind::MemberDeclaration)) {
        SyntaxRef only = sole_decl_specifier(inner);
        if (only && only.is(SyntaxKind::ClassSpecifier)) {
            EntityIndex saved = current_scope, saved_class = defining_class;
            current_scope = c;
            defining_class = {};
            AnalysisResult r = class_template_definition(n, only);
            current_scope = saved;
            defining_class = saved_class;
            /* [class.access.spec]/1: the member class template has the
               access of its member-declaration */
            SyntaxElement head_name =
                class_head_name(first_element(only.elements()));
            if (head_name && head_name.is_identifier()) {
                EntityIndex t =
                    entity_table.find(c, tokens.identifier(head_name.token()));
                /* (the name's entity: the template's, or the one holding
                   its name, hold_template_name) */
                if (t && (entity_table[t].template_record ||
                          entity_table[t].held_by_template))
                    entity_table[t].access = access;
            }
            return r;
        }
    }
    /* [temp.deduct.guide]: a deduction guide for a member class template */
    if (inner.is(SyntaxKind::DeductionGuide) && is_namespace(top)) {
        ScopedValue in_class(current_scope, c);
        ScopedValue not_defining(defining_class, {});
        return deduction_guide(n.template_declaration(),
                               inner.deduction_guide());
    }
    if ((!inner.is(SyntaxKind::FunctionDefinition,
                   SyntaxKind::MemberDeclaration)) ||
        !is_namespace(top))
        return not_supported_because(
            n, "temp.mem",
            "a member template that is no function or member declaration, or "
            "not in a class within a namespace");
    /* [ext:gnu_attributes] before it all; [class.ctor]/1: "Each
       decl-specifier in the decl-specifier-seq of a constructor
       declaration (if any) shall be friend, inline, constexpr, or an
       explicit-specifier" (and consteval, [dcl.consteval]) */
    uint32_t at = leading_gnu_attributes(inner);
    /* what follows the attributes, and what follows that */
    DeclarationTail declared(SyntaxRef(inner), at);
    if (inner.is(SyntaxKind::FunctionDefinition) && at < inner.size() &&
        !declares_special_member(c, declared.first) &&
        !(at + 1 < inner.size() &&
          declared.first.is(SyntaxKind::DeclSpecifierSeq) &&
          declares_special_member(c, declared.second)))
        return member_function_template(c, n, inner, access);
    /* [temp.mem]/1: a static data member variable template (defined in-class
       or declared only) */
    if (inner.is(SyntaxKind::MemberDeclaration) && at + 1 < inner.size() &&
        declared.first.is(SyntaxKind::DeclSpecifierSeq)) {
        SyntaxElement item = declared.second;
        if (item.is(SyntaxKind::MemberDeclaratorList) && item.size() == 1)
            item = first_element(item.elements());
        bool initialized_var = item.is(SyntaxKind::MemberDeclarator) &&
                               item.size() == 2 &&
                               last_element(item.elements())
                                   .is(SyntaxKind::BraceOrEqualInitializer,
                                       SyntaxKind::BracedInitList);
        bool declared_var = false;
        /* (or a partial specialization's template-id, declared only, after
           its ptr-operators) */
        SyntaxElement declared_id = item;
        while (declared_id.is(SyntaxKind::PtrDeclarator) &&
               declared_id.size() == 2)
            declared_id = last_element(declared_id.elements());
        /* (and its array bounds: static T x[]; in a class template's
           specialization a later definition may give the bound after a
           first use, define_variable_instantiation) */
        while (declared_id.is(SyntaxKind::NoptrDeclarator) &&
               declared_id.size() >= 3 &&
               first_element(declared_id.elements(1))
                   .is(PreprocessingOpOrPunc::LeftBracket))
            declared_id = first_element(declared_id.elements());
        if (!initialized_var &&
            (declared_id.is_identifier() ||
             declared_id.is(SyntaxKind::SimpleTemplateId))) {
            for (auto sp : declared.first.elements())
                if (sp.is(StandardKeyword::Static))
                    declared_var = true;
        }
        /* [temp.pre]/3: "A variable template at class scope is a static
           data member template": one without static is ill-formed (clang's
           "non-static data member cannot be declared as a template") */
        bool plain_declarator = declared_id.is_identifier() ||
                                item.is(SyntaxKind::SimpleTemplateId);
        if (item.is(SyntaxKind::MemberDeclarator) && item.size() == 2 &&
            first_element(item.elements(1))
                .is(SyntaxKind::BraceOrEqualInitializer,
                    SyntaxKind::BracedInitList))
            /* (a declarator with an initializer declares a variable,
               whatever its form: int *p{}, int a[2]{}) */
            plain_declarator = true;
        bool is_static = false;
        for (auto sp : first_element(inner.elements(at)).elements())
            if (sp.is(StandardKeyword::Static))
                is_static = true;
        if (plain_declarator && !is_static)
            return ill_formed(n,
                              "a variable template at class scope is a static "
                              "data member template",
                              "temp.pre");
        if (initialized_var || declared_var) {
            ScopedValue saved(current_scope, c);
            /* [temp.class.spec]/1: a partial specialization of a member
               variable template, its declarator a template-id */
            AnalysisResult r{};
            if (SyntaxRef id = variable_specialization_id(inner))
                r = variable_partial_specialization(n, inner, id, {});
            else
                r = variable_template_definition(n, inner);
            return r;
        }
    }
    /* [temp.mem]/1: a member class template only declared (defined outside
       the class) */
    if (inner.is(SyntaxKind::MemberDeclaration)) {
        SyntaxRef only = sole_decl_specifier(inner);
        if (only && only.is(SyntaxKind::ElaboratedTypeSpecifier)) {
            ScopedValue saved(current_scope, c);
            /* (a partial specialization only declared, as a defined one:
               class_specialization_definition, [temp.class.spec]/5) */
            ScopedValue not_defining(defining_class, {});
            return class_template_declaration(n, only);
        }
    }
    /* [temp.mem]/1: a member function template only declared (defined
       outside the class) */
    if (inner.is(SyntaxKind::MemberDeclaration) && at + 1 < inner.size() &&
        declared.first.is(SyntaxKind::DeclSpecifierSeq) &&
        !declares_special_member(c, declared.second))
        return member_function_template(c, n, inner, access);
    if (at < inner.size() && declared.first.is(SyntaxKind::DeclSpecifierSeq)) {
        /* (the template-parameters are not in scope here: a condition is
           analysed with the template's declarator, member_function_template;
           a template only declared records no explicit-ness, as with the
           keyword) */
        Specified s;
        VTRY(r, constructor_specifiers(declared.first, s, false));
        at++;
    }
    /* a constructor's or conversion function's declarator, not a destructor's
       (which [temp.mem]/3 does not allow a template of) */
    DeclarationTail special(SyntaxRef(inner), at);
    if (at >= inner.size() ||
        (!declares_special_member(c, special.first) &&
         !conversion_function_id_of(inner)) ||
        first_element(special.first.elements()).is(SyntaxKind::UnqualifiedId))
        return not_supported_because(
            n, "temp.mem",
            "a member template declaration with no recognised constructor or "
            "conversion declarator");
    return member_function_template(c, n, inner, access);
}

/*
 * A constructor template's decl-specifier-seq ([class.ctor]/1): constexpr,
 * consteval (as constexpr: [expr.const]/13's immediate invocations are not
 * told apart), inline, explicit and GNU attributes; any other is not
 * analysed.
 */
AnalysisResult SemanticAnalysis::constructor_specifiers(SyntaxRef seq,
                                                        Specified &s,
                                                        bool conditions)
{
    for (SyntaxElement x : seq.elements()) {
        if (x.is(SyntaxKind::GnuAttributeSpecifier)) {
            VTRY(r, gnu_attribute_specifier(x, s));
            continue;
        }
        /* [dcl.fct.spec]/2: explicit ( constant-expression ), a
           constructor template's too ([temp.mem]/1): "explicit(true)" is
           explicit; a value-dependent condition is decided where the
           specialization is declared */
        if (x.is(SyntaxKind::ExplicitSpecifier)) {
            if (!conditions)
                continue;
            if (names_dependent_entity(x.first_token(), x.end_token())) {
                s.explicit_dependent = true;
                continue;
            }
            bool constant = false, value = false;
            invalid_specialization_called = false;
            VTRY(r, bool_constant_expression(x, first_element(x.elements(2)),
                                             constant, value));
            /* (an error in a function's instantiation is a hard error, not
               a candidate dropped: not told apart here) */
            if (!constant && invalid_specialization_called)
                return not_supported_because(x, "temp.deduct",
                                             "an explicit-specifier that calls "
                                             "an invalid specialization");
            if (!constant)
                return ill_formed(x,
                                  "the constant-expression of an "
                                  "explicit-specifier shall be a "
                                  "contextually converted constant "
                                  "expression of type bool",
                                  "dcl.fct.spec");
            s.explicit_ = value;
            continue;
        }
        if (!x.is_token())
            return not_supported_because(
                seq, "temp.mem",
                "a constructor template specifier that is no keyword");
        switch (x.keyword()) {
        case StandardKeyword::Constexpr:
            s.constexpr_ = true;
            continue;
        case StandardKeyword::Consteval:
            s.constexpr_ = true;
            s.consteval_ = true;
            continue;
        case StandardKeyword::Inline:
            s.inline_ = true;
            continue;
        case StandardKeyword::Explicit:
            s.explicit_ = true;
            continue;
        default:
            /* [class.ctor.general]: a constructor has no return type */
            if (x.keyword() == StandardKeyword::Void ||
                x.keyword() == StandardKeyword::Int)
                return ill_formed(seq, "a constructor has no return type",
                                  "class.ctor.general");
            return not_supported_because(
                seq, "temp.mem",
                "a constructor template specifier other than constexpr, inline "
                "or explicit");
        }
    }
    return AnalysisResult::WellFormed;
}

/*
 * A constructor template's declarator d, of definition: its type a
 * function returning void, as a constructor's (special_member_declarator).
 */
AnalysisResult SemanticAnalysis::constructor_template_declarator(
    SyntaxRef definition, SyntaxElement d, QualifiedType &type,
    DeclaratorMeaning &m)
{
    type = QualifiedType::make(type_table.fundamental(FundamentalType::Void),
                               cv_none);
    ScopedValue<bool> allowed(enable_if_allowed, true);
    return declarator(definition, d, type, m);
}

/*
 * Whether the initializer of a member of class c (with constructors) is
 * not a constructor call on the member but the value of an aggregate
 * ([dcl.init.aggr], [dcl.init.list]/3.4: `{}` or `{...}`), which the
 * lowering builds and stores: right only when copying the value is
 * the same as initializing the member in place, c's copy and destructor
 * trivial ([class.copy.ctor]/11, [class.dtor]/8).
 */
bool SemanticAnalysis::aggregate_value_stored(EntityIndex c,
                                              SemanticIndex value) const
{
    const SemanticNode &n = semantics[value];
    /* [class.base.init]/9.1: a constructor call initializes the member
       itself, never a copy of it, also when the copy is trivial (LLVM's
       CommandLineCommonOptions: OptionCategory's constructor registers
       `this`, which a temporary left on the stack) */
    if (n.kind == SemanticNode::Kind::Construct)
        return false;
    if (n.kind != SemanticNode::Kind::InitializerList &&
        n.kind != SemanticNode::Kind::Zero) {
        /* [dcl.init]/17.6.1: a prvalue of the class itself (a call's
           result) initializes the member as the object; a trivial class's
           copy of it is the same */
        if (n.category != ValueCategory::Prvalue ||
            n.type.unqualified() != entity_table[c].type.unqualified())
            return false;
    }
    return trivial_class(c);
}

/*
 * [class.base.init]/9, [dcl.init.aggr]/4: a member of a class that is not
 * trivial can be initialized from a braced-init-list in place, element by
 * element (the lowering's initialize_list_into): a class without bases or an
 * array with an initializer for each element, whose elements of class type
 * are constructor calls or such lists.
 */
bool SemanticAnalysis::aggregate_built_in_place(SemanticIndex value) const
{
    const SemanticNode &n = semantics[value];
    if (n.kind != SemanticNode::Kind::InitializerList)
        return false;
    const struct Type &t = type_table[n.type.unqualified()];
    if (t.kind == Type::Kind::ClassType) {
        const Entity &c = entity_table[t.entity];
        if (c.union_ ||
            n.as<SemanticNode::Kind::InitializerList>().elements_count() !=
                c.member_count)
            return false;
    } else if (t.kind != Type::Kind::Array ||
               n.as<SemanticNode::Kind::InitializerList>().elements_count() !=
                   t.bound) {
        return false;
    }
    NodeList items = semantics.nodes(
        n.as<SemanticNode::Kind::InitializerList>().elements_first());
    for (uint32_t i = 0;
         i < n.as<SemanticNode::Kind::InitializerList>().elements_count();
         i++) {
        /* [dcl.init.aggr]/5.1: an element initialized from its default
           member initializer, the initializer's value (the lowering
           builds it in the element as it does a list's) */
        SemanticIndex element = items[i];
        if (semantics[element].kind ==
            SemanticNode::Kind::DefaultMemberInitializer)
            element = semantics[element]
                          .as<SemanticNode::Kind::DefaultMemberInitializer>()
                          .initializer();
        const SemanticNode &item = semantics[element];
        if (item.kind == SemanticNode::Kind::Construct &&
            !item.as<SemanticNode::Kind::Construct>().object())
            continue;
        const struct Type &of = type_table[item.type.unqualified()];
        if (of.kind != Type::Kind::ClassType && of.kind != Type::Kind::Array)
            continue;
        if (of.kind == Type::Kind::ClassType && trivial_class(of.entity))
            continue;
        /* [dcl.init]/6.3: a zero-initialized array of scalars or trivial
           classes (int field[33] of a {}) */
        if (of.kind == Type::Kind::Array &&
            item.kind == SemanticNode::Kind::Zero) {
            const struct Type *e = &of;
            while (e->kind == Type::Kind::Array)
                e = &type_table[e->operand.unqualified()];
            if (e->kind != Type::Kind::ClassType || trivial_class(e->entity))
                continue;
        }
        /* [dcl.init]/17.6.1, [class.copy.elision]/1: a prvalue of the
           element's own class (a call's result, as std::array<T, 3>{
           T::create(a), ...}) initializes the element itself */
        if (of.kind == Type::Kind::ClassType &&
            item.kind != SemanticNode::Kind::InitializerList &&
            item.kind != SemanticNode::Kind::Zero &&
            item.category == ValueCategory::Prvalue)
            continue;
        if (!aggregate_built_in_place(element))
            return false;
    }
    return true;
}

/* [class.base.init]/9: member m, an array of a class with a default
   constructor to call, each element default-initialized, first to last
   ([dcl.init]/7.2); statement is left 0 for any other member */
AnalysisResult
SemanticAnalysis::default_array_initialization(TokenIndex at, EntityIndex m,
                                               SemanticIndex &statement)
{
    const struct Type &record = type_table[entity_table[m].type.unqualified()];
    if (record.kind != Type::Kind::Array || !record.bound_known ||
        !record.bound)
        return AnalysisResult::WellFormed;
    /* an array of arrays' elements as one sequence ([dcl.array]/6) */
    QualifiedType et = record.operand;
    uint64_t bound = record.bound;
    while (type_table[et.unqualified()].kind == Type::Kind::Array) {
        const struct Type &inner = type_table[et.unqualified()];
        if (!inner.bound_known || !inner.bound)
            return AnalysisResult::WellFormed;
        bound *= inner.bound;
        et = inner.operand;
    }
    const struct Type &er = type_table[et.unqualified()];
    if (er.kind != Type::Kind::ClassType || !has_constructors(er.entity) ||
        trivial_defaulted_default_constructor(er.entity))
        return AnalysisResult::WellFormed;
    /* (the bound and element read before subobject and the pointer type
       add types, which may move record) */
    ExpressionMeaning arr;
    VTRY(r, subobject(at, m, arr));
    ExpressionMeaning elem =
        array_element_at_index(at, arr.node, et, ValueCategory::Lvalue);
    OwnedArray<ExpressionMeaning> none;
    InitializedValue value;
    VTRY(r2, construct(current_declaration, et, none, elem.node, value));
    statement = array_loop_statement(
        at, bound, false,
        statement_node(SemanticNode::Kind::ExpressionStatement, at,
                       value.node));
    return AnalysisResult::WellFormed;
}

/* whether a mem-initializer designates m, or, m being an anonymous union or
   struct, one of its members */
bool SemanticAnalysis::member_designated(
    EntityIndex m, const OwnedArray<DesignatedInitialization> &designated) const
{
    for (const DesignatedInitialization &d : designated)
        for (EntityIndex target = d.member; target;
             target = entity_table[entity_table[target].enclosing]
                          .details()
                          .anonymous_object)
            if (target == m)
                return true;
    return false;
}

AnalysisResult SemanticAnalysis::anonymous_member_initializers(
    TokenIndex at, EntityIndex anonymous,
    const OwnedArray<DesignatedInitialization> &designated,
    SemanticIndex &statement)
{
    OwnedArray<SemanticIndex> statements;
    uint32_t first = entity_table[anonymous].first_member;
    uint32_t count = entity_table[anonymous].member_count;
    /* [class.base.init]/9: no other variant member is initialized when
       one is designated */
    bool variant_designated = false;
    if (entity_table[anonymous].union_)
        for (auto &member : class_members.run(first, count))
            if (member_designated(member, designated))
                variant_designated = true;
    for (uint32_t i = 0; i < count; i++) {
        EntityIndex m = class_members[first + i];
        if (entity_table[m].kind != Entity::Kind::Variable ||
            !entity_table[m].nonstatic_member)
            continue;
        const struct Type record =
            type_table[entity_table[m].type.unqualified()];
        EntityIndex inner = {};
        if (record.kind == Type::Kind::ClassType &&
            entity_table[record.entity].details().anonymous_object == m)
            inner = record.entity;
        SemanticIndex made = {};
        for (const DesignatedInitialization &d : designated)
            if (d.member == m)
                made = d.statement;
        if (made) {
            statements.append(made);
            continue;
        }
        bool partly_designated = member_designated(m, designated);
        if (variant_designated && !partly_designated)
            continue;
        if (entity_table[m].details().default_initializer &&
            !partly_designated) {
            SyntaxRef init = entity_table[m].details().default_initializer;
            if (!entity_table[anonymous].union_)
                for (TokenIndex t = init.first_token(); t < init.end_token();
                     t++)
                    /* [expr.prim.this]: the address of the enclosing
                       object in a constant expression is not evaluated
                       for an unnamed struct's member yet */
                    if (syntax_parser.keyword_of(tokens[t]) ==
                        StandardKeyword::This)
                        return not_supported_because(
                            current_declaration, "expr.prim.this",
                            "this in a default member initializer of a member "
                            "of an anonymous struct");
            VTRY(r, default_member_initializer(at, m, made));
        } else if (inner) {
            VTRY(r, anonymous_member_initializers(at, inner, designated, made));
        } else if (record.kind == Type::Kind::ClassType &&
                   has_constructors(record.entity) &&
                   !trivial_defaulted_default_constructor(record.entity) &&
                   !entity_table[anonymous].union_) {
            /* [class.base.init]/9.3: default-initialized, constructed in
               place as an ordinary member is (clang's unnamed struct) */
            ExpressionMeaning object;
            VTRY(r, subobject(at, m, object));
            OwnedArray<ExpressionMeaning> none;
            InitializedValue value;
            VTRY(r2, construct(current_declaration, entity_table[m].type, none,
                               object.node, value));
            made = statement_node(SemanticNode::Kind::ExpressionStatement, at,
                                  value.node);
        } else if (!entity_table[anonymous].union_) {
            VTRY(r, default_array_initialization(at, m, made));
        }
        if (made)
            statements.append(made);
    }
    statement = block_statement(at, statements);
    return AnalysisResult::WellFormed;
}

/*
 * [class.base.init]/9.1: member e initialized from its default member
 * initializer ([class.mem]/10), analysed in the constructor ([class.mem]/6:
 * a complete-class context, `this` its object), and stored as by an
 * assignment to (*this).e.  A member of class type with constructors is
 * constructed in place, or, when its initializer is an aggregate's value
 * (aggregate_value_stored), stored; an array has no rules here yet.
 */
AnalysisResult
SemanticAnalysis::default_member_initializer(TokenIndex at, EntityIndex e,
                                             SemanticIndex &statement)
{
    QualifiedType type = entity_table[e].type;
    /* a copy: the initializer below can grow type_table */
    const struct Type record = type_table[type.unqualified()];
    SyntaxRef init = entity_table[e].details().default_initializer;
    /* before the analysis, which may move the tables */
    bool constructed =
        record.kind == Type::Kind::ClassType && has_constructors(record.entity);
    ExpressionMeaning object;
    VTRY(r, subobject(at, e, object));
    InitializedValue value;
    /* [ext:clang_source_location] a builtin in it is the constructor's */
    struct BoundAt {
        TokenIndex &place;
        TokenIndex before;
        ~BoundAt()
        {
            place = before;
        }
    } bound = {.place = source_location_at, .before = source_location_at};
    source_location_at = at;
    uint32_t locations_before = source_location_uses;
    /* [class.mem]/6: a default member initializer needed while it is
       being analysed (clang: "initializer for 'n' needed") */
    if (entity_table[e].initializer_active)
        return ill_formed(init,
                          "the default member initializer is needed "
                          "within itself",
                          "class.mem");
    entity_table[e].initializer_active = true;
    {
        ScopedValue<TokenIndex> horizon(
            lookup_horizon,
            member_initializer_horizon(entity_table[e].enclosing));
        ScopedValue member(initialized_member, e);
        r = initializer(init, type, value);
    }
    entity_table[e].initializer_active = false;
    if (r == AnalysisResult::IllFormed)
        member_initializer_failed = true;
    if (r != AnalysisResult::WellFormed)
        return r;
    /* [class.base.init]/11: "A temporary expression bound to a reference
       member from a default member initializer is ill-formed" */
    if ((record.kind == Type::Kind::LvalueReference ||
         record.kind == Type::Kind::RvalueReference) &&
        semantics[value.node].kind == SemanticNode::Kind::BindReference &&
        semantics[value.node].category == ValueCategory::Prvalue) {
        /* [impl.clang] clang reports it where a constructor using the initializer is
           defined, and none is when the class is only declared: the
           implicit definition's is not reported here */
        if (defining_defaulted_member)
            return not_supported_because(
                init, "class.base.init",
                "a temporary bound to a reference member in a defaulted "
                "constructor that may be unused");
        return ill_formed(init,
                          "a temporary expression bound to a reference "
                          "member from a default member initializer is "
                          "ill-formed",
                          "class.base.init");
    }
    /* [ext:clang_source_location] a builtin in the initializer is the
       constructor's place: a defaulted one is defined where it is first
       used or at the end of its class, whose place is not the
       declaration's that clang answers */
    if (defining_defaulted_member && source_location_uses != locations_before)
        entity_table[e].initializer_located = true;
    /* [dcl.init]/17.6.1: a prvalue of the class that is no constructor
       call (a function call's result) initializes the member itself,
       whatever the class's constructors do, as in a mem-initializer */
    /* [dcl.init]/8.2: value-initialization by a trivial default
       constructor zero-initializes the member itself, also one that
       cannot be copied (std::atomic<int> a{}) */
    if (constructed && !aggregate_value_stored(record.entity, value.node) &&
        semantics[value.node].kind == SemanticNode::Kind::Zero &&
        semantics[value.node].type.unqualified() == type.unqualified()) {
        entity_table.set(entity_table[e], &EntityDetails::initializer_throws,
                         EntityDetails::InitializerException::CannotThrow);
        statement = subobject_store(object, type, at, value.node, true);
        return AnalysisResult::WellFormed;
    }
    if (constructed && !aggregate_value_stored(record.entity, value.node) &&
        semantics[value.node].kind == SemanticNode::Kind::Call &&
        semantics[value.node].category == ValueCategory::Prvalue &&
        semantics[value.node].type.unqualified() == type.unqualified()) {
        statement = subobject_store(object, type, at, value.node, true);
        return AnalysisResult::WellFormed;
    }
    if (constructed && !aggregate_value_stored(record.entity, value.node) &&
        aggregate_built_in_place(value.node)) {
        statement = subobject_store(object, type, at, value.node, true);
        return AnalysisResult::WellFormed;
    }
    if (constructed && !aggregate_value_stored(record.entity, value.node) &&
        (semantics[value.node].kind != SemanticNode::Kind::Construct ||
         semantics[value.node].as<SemanticNode::Kind::Construct>().object()))
        /* [dcl.init]/17.6.1: a prvalue of the class, or no constructor
           call for the object: not analysed */
        return not_supported_because(
            init, "class.base.init",
            "a default member initializer of class type with no stored value "
            "or constructor call");
    /* [except.spec]/7: the initializer's own exceptions, which a
       constructor's exception specification when implicit is made of */
    bool throwing = false;
    size_t unsupported_before = unsupported.size();
    if (potentially_throwing(init, value.node, throwing) ==
        AnalysisResult::WellFormed) {
        entity_table.set(entity_table[e], &EntityDetails::initializer_throws,
                         EntityDetails::InitializerException::CannotThrow);
        if (throwing)
            entity_table.set(entity_table[e],
                             &EntityDetails::initializer_throws,
                             EntityDetails::InitializerException::MayThrow);
    }
    unsupported.resize(unsupported_before);
    if (constructed && !aggregate_value_stored(record.entity, value.node)) {
        /* [class.base.init]/9.1: the member's constructor, called on the
           member itself (the object of the construct node: 0 until now,
           as for a declared variable) */
        value.node = semantics.with(value.node, [&](SemanticNode &changed) {
            changed.edit<SemanticNode::Kind::Construct>().set_object(
                object.node);
        });
        statement = statement_node(SemanticNode::Kind::ExpressionStatement, at,
                                   value.node);
        return AnalysisResult::WellFormed;
    }
    statement = subobject_store(object, type, at, value.node);
    return AnalysisResult::WellFormed;
}

/*
 * The number of trailing parameters of function k with a default argument.
 * A member function's are analysed when its class is complete
 * (member_default_arguments), after its implicit special members are
 * declared: until then the parameters that have one, as written.
 */
uint32_t SemanticAnalysis::trailing_default_arguments(EntityIndex k) const
{
    uint32_t known = entity_table[k].details().default_arguments;
    for (const PendingDefaultArguments &p : pending_defaults) {
        if (p.function != k)
            continue;
        uint32_t trailing = 0;
        for (const auto &default_parameter :
             member_default_parameters.run(p.first, p.count)) {
            if (default_parameter.default_argument)
                trailing++;
            else
                trailing = 0;
        }
        common::keep_max(known, trailing);
    }
    return known;
}

/* whether constructor k of class c is a copy constructor X(cv X&)
   ([class.copy.ctor]/1) or a move constructor X(cv X&&) (/2), "and either
   there are no other parameters or else all other parameters have default
   arguments" */
bool SemanticAnalysis::copy_or_move_constructor(EntityIndex c,
                                                EntityIndex k) const
{
    const struct Type &f = type_table[entity_table[k].type.unqualified()];
    if (!f.parameter_count ||
        (f.parameter_count > 1 &&
         trailing_default_arguments(k) < f.parameter_count - 1))
        return false;
    const struct Type &p =
        type_table[type_table.parameters(entity_table[k].type.unqualified())[0]
                       .unqualified()];
    /* [special]/6: a constructor that a constrained defaulted one of its
       form superseded is no copy or move constructor of the class
       (libstdc++'s _Optional_base) */
    if (entity_table[k].constraint_unsatisfied) {
        if (p.kind == Type::Kind::RvalueReference &&
            entity_table[c].defaulted_move_constructor)
            return false;
        if (p.kind != Type::Kind::RvalueReference &&
            entity_table[c].defaulted_copy_constructor)
            return false;
    }
    return (p.kind == Type::Kind::LvalueReference ||
            p.kind == Type::Kind::RvalueReference) &&
           p.operand.unqualified() == entity_table[c].type.unqualified();
}

/* whether function k's first parameter is an rvalue reference (a move
   constructor's, of the copy_or_move_constructor ones) */
bool SemanticAnalysis::first_parameter_rvalue_reference(EntityIndex k) const
{
    const struct Type &f = type_table[entity_table[k].type.unqualified()];
    if (!f.parameter_count)
        return false;
    return type_table[type_table
                          .parameters(entity_table[k].type.unqualified())[0]
                          .unqualified()]
               .kind == Type::Kind::RvalueReference;
}

/* whether class c has a constructor other than a copy or move constructor
   whose first parameter is the class `from`, a base of it, or a reference to
   one: with `from` as its argument it is an identity or derived-to-base
   conversion, better than the copy or move constructor's user-defined
   conversion by a conversion function ([over.ics.rank]/2.1,
   [over.match.best]/2) */
bool SemanticAnalysis::constructor_takes_class(EntityIndex c,
                                               EntityIndex from) const
{
    for (EntityIndex k : constructors_of(c)) {
        if (copy_or_move_constructor(c, k))
            continue;
        if (type_table[entity_table[k].type.unqualified()].parameter_count < 1)
            continue;
        QualifiedType p =
            type_table.parameters(entity_table[k].type.unqualified())[0];
        const struct Type *t = &type_table[p.unqualified()];
        if (t->kind == Type::Kind::LvalueReference ||
            t->kind == Type::Kind::RvalueReference)
            t = &type_table[t->operand.unqualified()];
        if (t->kind != Type::Kind::ClassType)
            continue;
        bool ambiguous = false;
        if (t->entity == from || base_step(from, t->entity, ambiguous))
            return true;
    }
    return false;
}

/* whether class c declares a move constructor X(cv X&&)
   ([class.copy.ctor]/3, without default arguments) */
bool SemanticAnalysis::declares_move_constructor(EntityIndex c) const
{
    for (EntityIndex k : constructors_of(c)) {
        if (!copy_or_move_constructor(c, k))
            continue;
        QualifiedType p =
            type_table.parameters(entity_table[k].type.unqualified())[0];
        if (type_table[p.unqualified()].kind == Type::Kind::RvalueReference)
            return true;
    }
    return false;
}

/* declares_move_constructor without the implicitly declared one, which is
   no move constructor of the class definition ([class.copy.assign]/2) */
bool SemanticAnalysis::user_declares_move_constructor(EntityIndex c) const
{
    for (EntityIndex k : constructors_of(c)) {
        if (entity_table[k].implicit || !copy_or_move_constructor(c, k))
            continue;
        QualifiedType p =
            type_table.parameters(entity_table[k].type.unqualified())[0];
        if (type_table[p.unqualified()].kind == Type::Kind::RvalueReference)
            return true;
    }
    return false;
}

/* [class.copy.ctor]/8: "If the definition of a class X does not explicitly
   declare a move constructor, a non-explicit one will be implicitly declared
   as defaulted if and only if X does not have a user-declared copy
   constructor, copy assignment operator, move assignment operator, or
   destructor"; trivial, and so no entity, when the class copies its bytes */
bool SemanticAnalysis::trivial_implicit_move_declared(EntityIndex c)
{
    const Entity &x = entity_table[c];
    if (!tokens.files.behavior.has(LanguageFeature::RvalueReferences) ||
        !copies_bytes(c) || x.implicit_move_deleted ||
        x.defaulted_move_constructor || x.defaulted_copy_constructor ||
        x.defaulted_nonconst_copy_constructor ||
        x.details().user_copy_assignments || x.defaulted_copy_assignment ||
        x.defaulted_move_assignment || declares_move_constructor(c) ||
        declares_copy_constructor(c) || declares_move_assignment(c, false))
        return false;
    EntityIndex destructor = x.details().destructor;
    return !destructor || entity_table[destructor].implicit;
}

bool SemanticAnalysis::declares_copy_constructor(EntityIndex c) const
{
    for (EntityIndex k : constructors_of(c)) {
        if (entity_table[k].implicit || !copy_or_move_constructor(c, k))
            continue;
        /* (one a constrained defaulted copy constructor superseded: that
           one is the declaration, with no entity) */
        if (entity_table[k].constraint_unsatisfied &&
            entity_table[c].defaulted_copy_constructor)
            continue;
        QualifiedType p =
            type_table.parameters(entity_table[k].type.unqualified())[0];
        if (type_table[p.unqualified()].kind == Type::Kind::LvalueReference)
            return true;
    }
    return false;
}

/*
 * Whether a decl-specifier-seq has only function-specifiers analysis has
 * rules for on a constructor or destructor: constexpr and consteval
 * ([class.ctor]/1, [class.dtor]/1) and, in a class (virtual_specified), virtual
 * ([class.dtor]/1, [dcl.fct.spec]/2; on a constructor it is ill-formed,
 * left to special_member_declarator).
 */
bool SemanticAnalysis::function_specifiers_only(
    SyntaxRef seq, bool &constexpr_specified,
    Optional<bool &> virtual_specified, Optional<bool &> explicit_specified,
    Optional<bool &> inline_specified)
{
    constexpr_specified = false;
    bool virtual_seen = false, explicit_seen = false, inline_seen = false;
    bool constexpr_seen = false, consteval_seen = false;
    /* (explicit(...) with another explicit is an error, a repeated keyword
       a warning) */
    bool explicit_conditional = false;
    if (inline_specified)
        inline_specified.value() = false;
    if (explicit_specified)
        explicit_specified.value() = false;
    if (virtual_specified)
        virtual_specified.value() = false;
    for (SyntaxElement c : seq.elements()) {
        /* [ext:gnu_attributes] between the specifiers (libc++'s inline
           _LIBCPP_HIDE_FROM_ABI explicit X(...)): special_member_declarator
           applies them */
        if (c.is(SyntaxKind::GnuAttributeSpecifier))
            continue;
        if (c.is(SyntaxKind::ExplicitSpecifier)) {
            if (!explicit_specified || explicit_seen ||
                names_dependent_entity(c.first_token(), c.end_token()))
                return false;
            bool constant = false, value = false;
            size_t unsupported_before = unsupported.size();
            AnalysisResult r = bool_constant_expression(
                c, first_element(c.elements(2)), constant, value);
            unsupported.resize(unsupported_before);
            if (r != AnalysisResult::WellFormed || !constant)
                return false;
            explicit_seen = true;
            explicit_conditional = true;
            explicit_specified.value() = value;
            continue;
        }
        if (!c.is_token())
            return false;
        switch (c.keyword()) {
        case StandardKeyword::Constexpr:
        case StandardKeyword::Consteval:
            /* [impl.clang] a repeated function specifier is a warning
               (-Wduplicate-decl-specifier), as for the others below;
               [dcl.constexpr]/2: constexpr and consteval together are an
               error, left to the caller's diagnostic */
            if (c.keyword() == StandardKeyword::Constexpr)
                constexpr_seen = true;
            else
                consteval_seen = true;
            if (constexpr_seen && consteval_seen)
                return false;
            constexpr_specified = true;
            break;
        case StandardKeyword::Virtual:
            if (!virtual_specified)
                return false;
            virtual_seen = true;
            virtual_specified.value() = true;
            break;
        case StandardKeyword::Explicit:
            /* [class.ctor]/1: "an explicit-specifier" (the keyword alone;
               explicit ( constant-expression ) is a node) */
            if (!explicit_specified || explicit_conditional)
                return false;
            explicit_seen = true;
            explicit_specified.value() = true;
            break;
        case StandardKeyword::Inline:
            /* [class.ctor]/1: inline, where the caller takes it */
            if (!inline_specified)
                return false;
            inline_seen = true;
            inline_specified.value() = true;
            break;
        default:
            return false;
        }
    }
    return constexpr_specified || virtual_seen || explicit_seen || inline_seen;
}

/* the class t is, or refers to, else 0 */
EntityIndex SemanticAnalysis::class_or_reference_to(QualifiedType t) const
{
    const struct Type *record = &type_table[t.unqualified()];
    if (record->kind == Type::Kind::LvalueReference ||
        record->kind == Type::Kind::RvalueReference)
        record = &type_table[record->operand.unqualified()];
    if (record->kind != Type::Kind::ClassType)
        return {};
    return record->entity;
}

/*
 * A constructor or destructor declared in the member-specification of c.
 * [class.ctor]/3: "A constructor shall not be a coroutine.  A constructor
 * shall not have an explicit object parameter."; /4 "A return type shall
 * not be specified"; [class.dtor]/2: "A prospective destructor shall take
 * no arguments"; [class.dtor]/1: "Each decl-specifier of the
 * decl-specifier-seq of a prospective destructor declaration (if any) shall
 * be friend, inline, virtual, constexpr, or consteval."
 */
AnalysisResult SemanticAnalysis::special_member_declarator(
    EntityIndex c, SyntaxRef declaration, SyntaxElement d, Access access,
    bool definition, bool constexpr_specified, bool virtual_specified,
    bool explicit_specified, bool inline_specified)
{
    QualifiedType type = QualifiedType::make(
        type_table.fundamental(FundamentalType::Void), cv_none);
    DeclaratorMeaning m;
    function_cv = cv_none;
    function_ref = RefQualifier::None;
    in_member_declarator = true;
    /* [class.ctor]/1, until C++20: X<T>(int), the class's name with its
       template arguments */
    ScopedValue<bool> template_id(
        declarator_template_id,
        tokens.files.behavior.edition < StandardEdition::Cplusplus20 &&
            (entity_table[c].template_record || entity_table[c].instantiation));
    function_parameters.clear();
    ScopedValue<bool> deferral(enable_if_deferral_allowed, true);
    ScopedValue<uint32_t> deferred(enable_ifs_deferred, 0);
    ScopedValue<EntityIndex> special_class(special_member_class, c);
    AnalysisResult r = declarator(declaration, d, type, m);
    in_member_declarator = false;
    if (r != AnalysisResult::WellFormed)
        return r;
    /* [ext:gnu_attributes] before the declaration (libc++'s
       _LIBCPP_HIDE_FROM_ABI) */
    uint32_t attributes = leading_gnu_attributes(declaration);
    for (SyntaxElement part : declaration.elements()) {
        if (!attributes)
            break;
        attributes--;
        VTRY_SET(r, gnu_attribute_specifier(part, m));
    }
    /* ... and between the function-specifiers */
    uint32_t lead = leading_gnu_attributes(declaration);
    bool consteval_specified = false;
    if (declaration.size() > lead && first_element(declaration.elements(lead))
                                         .is(SyntaxKind::DeclSpecifierSeq)) {
        for (SyntaxElement x :
             first_element(declaration.elements(lead)).elements()) {
            if (x.is(StandardKeyword::Consteval))
                consteval_specified = true;
            if (x.is(SyntaxKind::GnuAttributeSpecifier)) {
                VTRY_SET(r, gnu_attribute_specifier(x, m));
            }
        }
    }
    /* [dcl.fct.default]: a member function's default arguments are a
       complete-class context ([class.mem]/6): analysed with the class
       complete (member_default_arguments) */
    OwnedArray<ParameterMeaning> listed;
    bool has_defaults = false;
    for (const ParameterMeaning &p : function_parameters) {
        listed.append(p);
        if (p.default_argument)
            has_defaults = true;
    }
    if (!m.has_id || m.qualifier || m.aligned ||
        (m.gnu_flags & (GnuFlag::Packed | GnuFlag::Used)))
        return not_supported_because(
            declaration, "class.ctor",
            "a constructor or destructor with a qualified or missing name, "
            "alignment, packed or used");
    VTRY_SET(r,
             refuse_unapplied_attributes(declaration, m.gnu_flags, m.section));
    if (function_qualified())
        /* [class.ctor]/5: "A constructor shall not be declared const,
           volatile, or const volatile"; [class.dtor]/3 likewise */
        return ill_formed_at_token(m.id,
                                   "a constructor or destructor shall not be "
                                   "declared const, volatile, or const "
                                   "volatile",
                                   "class.ctor");
    const struct Type &f = type_table[type.unqualified()];
    if (f.variadic && m.destructor)
        return not_supported_because(declaration, "dcl.fct",
                                     "a variadic destructor");
    CheckedSpan<const QualifiedType> parameters =
        type_table.parameters(type.unqualified());
    /* [over.load]/2: constructors whose trailing requires-clauses differ
       overload (as member_declarator's functions, whose clauses are not
       compared) */
    bool trailing_requires = false;
    SyntaxRef requires_clause{};
    for (auto child : declaration.elements())
        if (child.is(SyntaxKind::RequiresClause)) {
            trailing_requires = true;
            requires_clause = child;
        }
    Entity::SpecialMember kind = Entity::SpecialMember::Constructor;
    if (m.destructor && constexpr_specified &&
        !tokens.files.behavior.has(LanguageFeature::ConstexprDestructors))
        return ill_formed(declaration, "a constexpr destructor requires C++20",
                          "dcl.constexpr");
    if (explicit_specified && m.destructor)
        /* [dcl.fct.spec]/3: "An explicit-specifier shall be used only in
           the declaration of a constructor or conversion function within
           its class definition" (clang's error) */
        return not_supported_because(declaration, "dcl.fct.spec",
                                     "an explicit destructor");
    if (virtual_specified && !m.destructor)
        /* [class.ctor]/1 lists no virtual: clang's "constructor cannot be
           declared 'virtual'" */
        return not_supported_because(declaration, "class.ctor",
                                     "a virtual constructor");
    if (m.destructor && consteval_specified)
        /* [dcl.constexpr]/2: "A destructor, an allocation function, or a
           deallocation function shall not be declared with the consteval
           specifier." */
        return ill_formed_at_token(m.id,
                                   "a destructor shall not be declared "
                                   "consteval",
                                   "dcl.constexpr");
    if (m.destructor) {
        kind = Entity::SpecialMember::Destructor;
        if (f.parameter_count)
            return ill_formed_at_token(m.id,
                                       "a prospective destructor shall take "
                                       "no arguments",
                                       "class.dtor");
        if (entity_table[c].details().destructor)
            return ill_formed_at_token(m.id,
                                       "a member shall not be declared twice "
                                       "in the member-specification",
                                       "class.mem");
    } else {
        /* [dcl.fct.default]/9: a copy or move constructor's default
           argument that needs the constructor itself ("recursive
           evaluation of default argument", clang): not told apart from
           one that does not */
        /* (a first parameter of type cv X is /5's error, below) */
        bool by_reference = false;
        if (f.parameter_count > 1) {
            Type::Kind first = type_table[parameters[0].unqualified()].kind;
            by_reference = first == Type::Kind::LvalueReference ||
                           first == Type::Kind::RvalueReference;
        }
        if (has_defaults && f.parameter_count > 1 &&
            listed.size() == f.parameter_count && listed[1].default_argument &&
            by_reference && class_or_reference_to(parameters[0]) == c)
            for (uint32_t i = 1; i < f.parameter_count; i++) {
                if (class_or_reference_to(parameters[i]) != c)
                    continue;
                /* [dcl.fct.default]/9: a default argument X(...) is a
                   prvalue of the class: initializing the parameter from it
                   calls this constructor where it is copied (a reference
                   binds a copy before C++11, a value before C++17):
                   clang's "recursive evaluation of default argument" */
                /* [dcl.fct.default]/9: a default argument that is a call
                   of the class's own function returning X& is an lvalue
                   of the class: a parameter of type X copies it with this
                   constructor, in every edition */
                if (listed[i].default_argument &&
                    parameters[i].unqualified() ==
                        entity_table[c].type.unqualified() &&
                    names_member_returning_reference(listed[i].default_argument,
                                                     c))
                    return ill_formed_at_token(
                        m.id, "recursive evaluation of default argument",
                        "dcl.fct.default");
                /* (an lvalue reference binds to that lvalue directly,
                   [dcl.init.ref]/5.1: no copy) */
                if (listed[i].default_argument &&
                    type_table[parameters[i].unqualified()].kind ==
                        Type::Kind::LvalueReference &&
                    names_member_returning_reference(listed[i].default_argument,
                                                     c))
                    continue;
                if (!listed[i].default_argument ||
                    !names_class_call(listed[i].default_argument, c))
                    return not_supported_because(
                        declaration, "dcl.fct.default",
                        "a copy or move constructor with a further "
                        "parameter of its own class");
                /* (from C++11 a move constructor, declared here or
                   further on, may take the prvalue: not told apart) */
                if (tokens.files.behavior.edition ==
                        StandardEdition::Cplusplus98 &&
                    !declares_move_constructor(c))
                    return ill_formed_at_token(
                        m.id, "recursive evaluation of default argument",
                        "dcl.fct.default");
                return not_supported_because(
                    declaration, "dcl.fct.default",
                    "a copy or move constructor with a further parameter of "
                    "its own class");
            }
        for (uint32_t i = 0; i < f.parameter_count; i++) {
            /* [class.copy.ctor]/5: "A declaration of a constructor for a
               class X is ill-formed if its first parameter is of type cv X
               and either there are no other parameters or else all other
               parameters have default arguments." */
            if (i == 0 &&
                (f.parameter_count == 1 ||
                 (listed.size() == f.parameter_count &&
                  listed[1].default_argument)) &&
                parameters[0].unqualified() ==
                    entity_table[c].type.unqualified())
                return ill_formed_at_token(m.id,
                                           "a constructor for a class X is "
                                           "ill-formed if its only parameter "
                                           "is of type cv X",
                                           "class.copy.ctor");
        }
        for (EntityIndex k : constructors_of(c))
            if (entity_table[k].type == type && !trailing_requires &&
                !entity_table[k].trailing_requires &&
                !entity_table[k].constraint_unsatisfied &&
                /* [ext:gnu_attributes] [impl.clang] a constructor with
                   clang's enable_if is another than one without */
                entity_table[k].gnu_flags.has(GnuFlag::EnableIf) ==
                    m.gnu_flags.has(GnuFlag::EnableIf))
                /* [class.mem]/5, [over.load] */
                return ill_formed_at_token(m.id,
                                           "a member shall not be declared "
                                           "twice in the member-specification",
                                           "class.mem");
    }
    /* [dcl.constexpr]/3: "if the function is a constructor or destructor,
       its class shall not have any virtual base classes": a constructor
       defined with a body (clang's "constexpr constructor not allowed in
       struct with virtual base class"); one only declared, defaulted
       (clang rejects it too, with another reason) or deleted ([ext.clang] clang
       accepts it) is not analysed */
    if (constexpr_specified && entity_table[c].details().virtual_base_count &&
        definition && !m.destructor)
        return ill_formed_at_token(m.id,
                                   "the class of a constexpr constructor "
                                   "shall not have any virtual base classes",
                                   "dcl.constexpr");
    if (constexpr_specified && entity_table[c].details().virtual_base_count)
        return not_supported_because(declaration, "dcl.constexpr",
                                     "a constexpr constructor or destructor of "
                                     "a class with virtual bases");
    EntityIndex e =
        entity_table.make(Entity::Kind::Function, entity_table[c].name, c);
    Entity &x = entity_table[e];
    x.type = type;
    x.trailing_requires = trailing_requires;
    if (requires_clause)
        entity_table.set(x, &EntityDetails::trailing_constraint,
                         requires_clause);
    x.exceptions = resolved_exceptions(m.exceptions, type, m.gnu_flags);
    /* [class.mem]/6: a noexcept-specifier analysed at the class's closing
       } (member_noexcept_specifiers), as a member function's (abseil's
       FixedArray(const FixedArray&) noexcept(NoexceptCopyable())) */
    if (deferred_noexcept) {
        PendingNoexcept p;
        p.function = e;
        p.specifier = deferred_noexcept;
        p.first_parameter = deferred_first_parameter;
        p.parameter_count = deferred_parameter_count;
        p.cv = function_cv;
        pending_noexcepts.append(p);
        deferred_noexcept = {};
    }
    x.nonstatic_member = true;
    x.special = kind;
    /* [class.ctor]/1, [class.dtor]/1: the declarator-id is the class's
       injected-class-name (the bindings dump gives it the class's key) */
    if (m.id)
        used(m.id, c);
    /* [ext:gnu_attributes] its symbol's */
    x.gnu_flags = m.gnu_flags & (gnu_function_symbol_flags | GnuFlag::EnableIf |
                                 GnuFlag::Unavailable);
    /* (a condition evaluated per call has no mangled form kept, so the
       constructor's symbol is refused: all of them or none) */
    if (m.enable_if && !enable_ifs_deferred)
        entity_table.set(x, &EntityDetails::enable_if, m.enable_if);
    x.abi_tag = m.abi_tag;
    x.explicit_ = explicit_specified;
    /* [class.mfct]/1: defined in its class, an inline member function;
       [dcl.constexpr]/1: "A function or static data member declared with
       the constexpr or consteval specifier is implicitly an inline
       function or variable" */
    x.inline_ = definition || constexpr_specified || inline_specified;
    x.constexpr_ = constexpr_specified;
    /* [dcl.constexpr]/2: "A function or constructor declared with the
       consteval specifier is called an immediate function." */
    x.immediate = consteval_specified;
    x.defined = definition;
    x.access = access;
    x.linkage_of_name = entity_table[c].linkage_of_name;
    entity_table.add_declaration(e, declaration);
    if (has_defaults)
        defer_default_arguments(e, declaration, listed);
    diagnose_if_declared(declaration, e);
    enable_if_declared(declaration, e);
    if (kind == Entity::SpecialMember::Destructor) {
        entity_table.set(entity_table[c], &EntityDetails::destructor, e);
    } else if (!entity_table[c].details().first_constructor) {
        entity_table.set(entity_table[c], &EntityDetails::first_constructor, e);
    } else {
        EntityIndex k = entity_table[c].details().first_constructor;
        while (entity_table[k].details().next_constructor)
            k = entity_table[k].details().next_constructor;
        entity_table.set(entity_table[k], &EntityDetails::next_constructor, e);
    }
    last_declared = e;
    if (kind == Entity::SpecialMember::Destructor) {
        /* [class.virtual]/7: a virtual destructor, declared so or
           overriding a base's ([class.dtor]/13) */
        /* virt_override, virt_final: the destructor's virt-specifier-seq
           (member_declaration) */
        AnalysisResult r3 =
            virtual_member(c, e, declaration, m.id, virtual_specified);
        virt_override = virt_final = virt_pure = false;
        return r3;
    }
    return AnalysisResult::WellFormed;
}

/*
 * A constructor or destructor whose function-body is = default or
 * = delete.  [dcl.fct.def.delete]/1: a deleted definition; /2 a use of it
 * is ill-formed (a constructor's, a delete-expression's destructor).
 * [dcl.fct.def.default]/5: "Explicitly-defaulted functions and
 * implicitly-declared functions are collectively called defaulted
 * functions, and the implementation shall provide implicit definitions
 * for them ... A function is user-provided if it is user-declared and not
 * explicitly defaulted or deleted on its first declaration."  A defaulted
 * default constructor, copy constructor X(const X&) or destructor is
 * declared as the implicit one would be (implicit_special_members: no
 * entity when it is trivial); a public one only, without constexpr.
 */
AnalysisResult SemanticAnalysis::defaulted_or_deleted_special_member(
    EntityIndex c, SyntaxRef n, SyntaxElement d, SyntaxElement body,
    Access access, bool constexpr_specified, bool virtual_specified,
    bool explicit_specified, bool constrained)
{
    auto form = body.function_body();
    if (form.deleted()) {
        /* [dcl.fct.spec]: explicit on a deleted constructor, which stays
           a candidate of direct-initialization only ([over.match.ctor]) */
        VTRY(r, special_member_declarator(
                    c, n, d, access, false, constexpr_specified,
                    virtual_specified, explicit_specified));
        /* a deleted destructor (libc++'s __nat): the class's destructor,
           deleted, which a delete-expression checks (deleted_use); an
           object of the class is never destroyed in a well-formed
           program */
        return deleted_definition(n, last_declared);
    }
    if (!form.defaulted())
        return not_supported_because(
            n, "dcl.fct.def.general",
            "a special member body that is neither deleted nor defaulted");
    QualifiedType type = QualifiedType::make(
        type_table.fundamental(FundamentalType::Void), cv_none);
    DeclaratorMeaning m;
    function_cv = cv_none;
    function_ref = RefQualifier::None;
    in_member_declarator = true;
    function_parameters.clear();
    AnalysisResult r = declarator(n, d, type, m);
    in_member_declarator = false;
    if (r != AnalysisResult::WellFormed)
        return r;
    if (!m.has_id || m.qualifier || function_qualified() || m.aligned ||
        m.gnu_flags)
        return not_supported_because(
            n, "dcl.fct.def.default",
            "a defaulted special member with a qualified or missing name, "
            "cv-qualifier, alignment or GNU attribute");
    /* [class.ctor]/1, [class.dtor]/1: the injected-class-name */
    if (m.id)
        used(m.id, c);
    for (const ParameterMeaning &parameter : function_parameters)
        if (parameter.default_argument)
            return ill_formed(
                n, "a defaulted special member with a default argument",
                "dcl.fct.def.default");
    const struct Type &f = type_table[type.unqualified()];
    if (f.variadic)
        return not_supported_because(n, "dcl.fct.def.default",
                                     "a variadic defaulted special member");
    Entity &x = entity_table[c];
    if (m.exceptions.written &&
        m.exceptions.allows != ExceptionSpecification::Allowance::None)
        x.defaulted_member_throws = true;
    /* [dcl.fct.def.default]/3: constexpr only if constexpr-compatible.  The
       default, copy and move constructors of a class without virtual bases
       are ([class.default.ctor]/4, [class.copy.ctor]/13 with
       [dcl.constexpr]/4 as of C++20, which no longer asks for every member
       to be initialized); the other functions are not analysed */
    if (constexpr_specified && x.details().virtual_base_count)
        /* [dcl.constexpr]/4.1 (before C++26's P3074 reading): clang's
           "cannot be 'constexpr' in a class with virtual base class" */
        return ill_formed(n,
                          "a defaulted constructor of a class with a virtual "
                          "base class cannot be constexpr",
                          "dcl.constexpr");
    if (m.destructor) {
        /* [class.dtor]/4: as the implicitly-declared destructor */
        /* [class.dtor]/1: a class has one destructor: a second declaration
           in the class body, with no parameters, is clang's "destructor
           cannot be redeclared" (a definition outside the class is the
           first one's) */
        if (x.details().destructor && defining_class == c &&
            !f.parameter_count && !explicit_specified)
            return ill_formed(n, "a destructor shall not be declared twice",
                              "class.dtor");
        if (x.details().destructor || f.parameter_count || explicit_specified)
            return not_supported_because(n, "dcl.fct.def.default",
                                         "a defaulted destructor declared "
                                         "again, with parameters or explicit");
        if (!virtual_specified)
            return AnalysisResult::WellFormed;
        /* virtual ~X() = default: the implicit destructor's definition,
           virtual ([class.virtual]/7) */
        declare_implicit(c, ImplicitMember::Destructor);
        EntityIndex e = entity_table[c].details().destructor;
        entity_table[e].access = access;
        if (constexpr_specified)
            entity_table[e].constexpr_ = true;
        entity_table.add_declaration(e, n);
        virt_override = virt_final = virt_pure = false;
        return virtual_member(c, e, n, m.id, true);
    }
    if (!f.parameter_count) {
        if (x.defaulted_default_constructor)
            return not_supported_because(
                n, "class.mem", "a second defaulted default constructor");
        x.defaulted_default_constructor = true;
        x.explicit_default_constructor = explicit_specified;
        entity_table.set(x, &EntityDetails::defaulted_default_ctor_at,
                         n.first_token());
        if (access != Access::Public) {
            declare_implicit(c, ImplicitMember::DefaultConstructor);
            EntityIndex constructor =
                entity_table[c].details().first_constructor;
            while (entity_table[constructor].details().next_constructor)
                constructor =
                    entity_table[constructor].details().next_constructor;
            entity_table[constructor].access = access;
        }
        return AnalysisResult::WellFormed;
    }
    CheckedSpan<const QualifiedType> parameters =
        type_table.parameters(type.unqualified());
    const struct Type &first = type_table[parameters[0].unqualified()];
    /* explicit on a defaulted copy or move constructor takes it out of
       copy-initialization only ([over.match.ctor]/1), where a well-formed
       program has no use for it: it is declared as the implicit one is
       ([impl.defects] a copy-initialization that should be ill-formed is
       accepted) */
    if (f.parameter_count == 1 && first.kind == Type::Kind::LvalueReference &&
        first.operand.unqualified() == x.type.unqualified() &&
        first.operand.cv() == cv_const) {
        /* [class.copy.ctor]/7's X(const X&), as implicitly declared */
        for (EntityIndex k : constructors_of(x))
            /* (an earlier move constructor is another function:
               [class.copy.ctor]/1, /2) */
            if (copy_or_move_constructor(c, k) &&
                type_table[type_table
                               .parameters(
                                   entity_table[k].type.unqualified())[0]
                               .unqualified()]
                        .kind == Type::Kind::LvalueReference) {
                /* (only a constructor of this very signature is replaced:
                   X(X&) and X(const X&, int = 0) stay candidates) */
                /* ([over.match.best]/2.6: the parameter-type-lists
                   are the same, whatever the exception specifications) */
                if (constrained &&
                    type_table.parameters(
                        entity_table[k].type.unqualified())[0] !=
                        type_table.parameters(type.unqualified())[0])
                    continue;
                /* [special]/6, [temp.constr.order]: this one is satisfied
                   and more constrained than an unconstrained copy
                   constructor, which is then no eligible one (libstdc++'s
                   _Optional_base) */
                if (constrained && !entity_table[k].trailing_requires &&
                    !entity_table[k].constraint_unsatisfied) {
                    entity_table[k].constraint_unsatisfied = true;
                    entity_table[k].superseded = true;
                    continue;
                }
                return not_supported_because(
                    n, "class.mem",
                    "a defaulted copy constructor in a class with an earlier "
                    "copy constructor");
            }
        x.defaulted_copy_constructor = true;
        if (access > x.details().defaulted_constructor_access)
            entity_table.set(entity_table[c],
                             &EntityDetails::defaulted_constructor_access,
                             access);
        return AnalysisResult::WellFormed;
    }
    /* [class.copy.ctor]/3: X(X&&) = default, the move constructor as
       implicitly declared; its triviality is checked with the class's
       subobjects (implicit_special_members) */
    if (f.parameter_count == 1 && first.kind == Type::Kind::RvalueReference &&
        first.operand == QualifiedType::make(x.type.unqualified(), cv_none)) {
        if (constrained && !x.defaulted_move_constructor &&
            declares_move_constructor(c)) {
            /* (as the copy constructor above: an unconstrained move
               constructor is no eligible one) */
            bool superseded = true;

            for (EntityIndex k : constructors_of(x))
                if (copy_or_move_constructor(c, k) &&
                    type_table[type_table
                                   .parameters(
                                       entity_table[k].type.unqualified())[0]
                                   .unqualified()]
                            .kind == Type::Kind::RvalueReference) {
                    /* (another signature stays a candidate) */
                    if (type_table.parameters(
                            entity_table[k].type.unqualified())[0] !=
                        type_table.parameters(type.unqualified())[0])
                        continue;
                    if (entity_table[k].trailing_requires ||
                        entity_table[k].constraint_unsatisfied) {
                        superseded = false;
                        continue;
                    }
                    entity_table[k].constraint_unsatisfied = true;
                    entity_table[k].superseded = true;
                }
            if (!superseded)
                return not_supported_because(n, "class.mem",
                                             "a defaulted move constructor in "
                                             "a class that already declares "
                                             "one");
        } else if (x.defaulted_move_constructor || declares_move_constructor(c))
            return not_supported_because(n, "class.mem",
                                         "a defaulted move constructor in a "
                                         "class that already declares one");
        x.defaulted_move_constructor = true;
        if (access > x.details().defaulted_constructor_access)
            entity_table.set(entity_table[c],
                             &EntityDetails::defaulted_constructor_access,
                             access);
        return AnalysisResult::WellFormed;
    }
    /* [dcl.fct.def.default]/2: "The type T1 of an explicitly defaulted
       special member function F is allowed to differ from the type T2 it
       would have had if it were implicitly declared, in that T1 may have a
       reference to non-const first parameter where T2 has a reference to
       const" (C++20): X(X&) = default, declared as the implicit one of that
       form is, with the access it was written with */
    if (f.parameter_count == 1 && first.kind == Type::Kind::LvalueReference &&
        first.operand == QualifiedType::make(x.type.unqualified(), cv_none) &&
        !explicit_specified && !virtual_specified) {
        for (EntityIndex k : constructors_of(x)) {
            if (!copy_or_move_constructor(c, k))
                continue;
            const struct Type &p = type_table
                [type_table.parameters(entity_table[k].type.unqualified())[0]
                     .unqualified()];
            if (p.kind == Type::Kind::LvalueReference &&
                !p.operand.cv().has(cv_const))
                return not_supported_because(
                    n, "class.mem",
                    "a defaulted copy constructor in a class with an earlier "
                    "copy constructor of the same form");
        }
        /* (the access of a trivial one has no entity to check) */
        if (access != Access::Public || x.defaulted_nonconst_copy_constructor)
            return not_supported_because(
                n, "dcl.fct.def.default",
                "a defaulted X(X&) that is not public or declared twice");
        entity_table[c].defaulted_nonconst_copy_constructor = true;
        return AnalysisResult::WellFormed;
    }
    /* [dcl.fct.def.default]/2: a defaulted copy or move constructor's
       parameter is a reference to X, to const X or (a copy's) volatile-free:
       a volatile one, or a const rvalue reference, is neither */
    if (f.parameter_count == 1 &&
        (first.kind == Type::Kind::LvalueReference ||
         first.kind == Type::Kind::RvalueReference) &&
        first.operand.unqualified() == x.type.unqualified() &&
        tokens.files.behavior.edition < StandardEdition::Cplusplus20 &&
        (first.operand.cv().has(cv_volatile) ||
         (first.kind == Type::Kind::RvalueReference &&
          first.operand.cv().has(cv_const))))
        return ill_formed(n,
                          "the parameter of an explicitly-defaulted copy or "
                          "move constructor may not be volatile, nor a move's "
                          "const",
                          "dcl.fct.def.default");
    return not_supported_because(n, "dcl.fct.def.default",
                                 "a defaulted constructor that is no default, "
                                 "const copy or move constructor");
}

/*
 * X& operator=(const X&) = default in class X: [dcl.fct.def.default]/5, not
 * user-provided; declared as [class.copy.assign]/2's implicit one would be
 * ("X& X::operator=(const X&)", inline), which analysis declares
 * no entity for (assigned_bitwise looks the operator up and finds none).
 * Protected or private, it is an entity even when trivial
 * (implicit_assignments).  Not analysed: another parameter type, a cv- or
 * ref-qualifier, default arguments, the specifiers static, virtual,
 * constexpr, friend.  Unlike the implicit one it suppresses the implicit
 * move constructor and move assignment operator ([class.copy.ctor]/8,
 * [class.copy.assign]/4), which analysis does not declare either.
 */
AnalysisResult SemanticAnalysis::defaulted_copy_assignment(EntityIndex c,
                                                           SyntaxRef n,
                                                           SyntaxElement d,
                                                           const Specified &s,
                                                           Access access)
{
    if (!s.has_type || s.typedef_ || s.static_ || s.extern_ || s.virtual_ ||
        s.friend_ || s.explicit_ || s.declares_class || s.aligned)
        return not_supported_because(
            n, "dcl.fct.def.default",
            "a defaulted assignment that has no type or has a "
            "specifier such as static or virtual");
    if (s.constexpr_ && entity_table[c].details().virtual_base_count)
        return not_supported_because(
            n, "dcl.fct.def.default",
            "a constexpr defaulted assignment in a class with virtual bases");
    QualifiedType type = s.type;
    DeclaratorMeaning m;
    function_cv = cv_none;
    function_ref = RefQualifier::None;
    in_member_declarator = true;
    function_parameters.clear();
    AnalysisResult r = declarator(n, d, type, m);
    in_member_declarator = false;
    if (r != AnalysisResult::WellFormed)
        return r;
    if (m.has_id && m.operator_function &&
        m.implemented != PreprocessingOpOrPunc::Equal)
        return not_supported_because(
            n, "dcl.fct.def.default",
            "a defaulted operator that is no copy or move assignment "
            "(a comparison operator, [class.compare.default])");
    /* [dcl.fct.def.default]/2: "T1 and T2 may have differing
       ref-qualifiers" (X& operator=(const X&) & = default, clang's
       APSIntPtr); the class keeps the implicit one's unqualified type, so
       an assignment to an rvalue is not diagnosed, and one beside another
       user-declared assignment is refused (class_definition) */
    /* [dcl.fct.def.default]/2: the type of an explicitly defaulted
       function shall match the implicit declaration's: a cv-qualified
       copy assignment differs */
    if (m.has_id && m.operator_function &&
        m.implemented == PreprocessingOpOrPunc::Equal && !m.qualifier &&
        function_cv)
        return ill_formed(n,
                          "an explicitly defaulted copy assignment operator "
                          "shall not be cv-qualified",
                          "dcl.fct.def.default");
    if (!m.has_id || m.qualifier || function_cv || m.aligned ||
        !m.operator_function || m.implemented != PreprocessingOpOrPunc::Equal)
        return not_supported_because(
            n, "dcl.fct.def.default",
            "a defaulted function that is no operator, or is declared with "
            "a qualifier, cv-qualifier or alignment");
    for (const ParameterMeaning &parameter : function_parameters)
        if (parameter.default_argument)
            return ill_formed(n,
                              "an explicitly defaulted assignment operator "
                              "shall have no default argument",
                              "dcl.fct.def.default");
    const struct Type &f = type_table[type.unqualified()];
    if (f.kind != Type::Kind::Function || f.variadic || f.parameter_count != 1)
        return not_supported_because(n, "dcl.fct.def.default",
                                     "a defaulted operator that is not a "
                                     "function of exactly one parameter");
    const Entity &x = entity_table[c];
    const struct Type &result = type_table[f.operand.unqualified()];
    const struct Type &first =
        type_table[type_table.parameters(type.unqualified())[0].unqualified()];
    bool returns_itself =
        !f.operand.cv() && result.kind == Type::Kind::LvalueReference &&
        result.operand == QualifiedType::make(x.type.unqualified(), cv_none);
    /* [dcl.fct.def.default]/2: "if F is an assignment operator, and the
       return type of T1 differs from the return type of T2 or T1's
       parameter type is not a reference, the program is ill-formed" */
    if (!returns_itself || (first.kind != Type::Kind::LvalueReference &&
                            first.kind != Type::Kind::RvalueReference))
        return ill_formed(n,
                          "a defaulted assignment operator shall return X& and "
                          "take a reference",
                          "dcl.fct.def.default");
    if (!((first.kind == Type::Kind::LvalueReference &&
           (first.operand ==
                QualifiedType::make(x.type.unqualified(), cv_const) ||
            first.operand ==
                QualifiedType::make(x.type.unqualified(), cv_none))) ||
          /* [class.copy.assign]/3: X& operator=(X&&) = default */
          (first.kind == Type::Kind::RvalueReference &&
           first.operand ==
               QualifiedType::make(x.type.unqualified(), cv_none)))) {
        /* a volatile parameter, or a move's const one, is neither form */
        if (first.operand.unqualified() == x.type.unqualified() &&
            tokens.files.behavior.edition < StandardEdition::Cplusplus20 &&
            (first.operand.cv().has(cv_volatile) ||
             (first.kind == Type::Kind::RvalueReference &&
              first.operand.cv().has(cv_const))))
            return ill_formed(n,
                              "the parameter of an explicitly-defaulted "
                              "assignment operator may not be volatile, nor "
                              "a move's const",
                              "dcl.fct.def.default");
        return not_supported_because(
            n, "dcl.fct.def.default",
            "a defaulted assignment whose parameter type is not the implicit "
            "declaration's");
    }
    bool move = first.kind == Type::Kind::RvalueReference;
    /* a second one, or beside a user-declared copy assignment operator */
    LookupResult found = lookup_qualified(
        c, operator_name(PreprocessingOpOrPunc::Equal), LookupFilter::Any);
    /* [class.member.lookup]/4: c's own declaration hides its bases': two
       bases that each declare operator= make no ambiguity for a class that
       declares none yet (libstdc++'s variant: _Variant_base and
       _Enable_copy_move) */
    if (found.ambiguous) {
        bool own = false;
        for (EntityIndex f2 = entity_table.find(
                 c, operator_name(PreprocessingOpOrPunc::Equal));
             f2 && entity_table[f2].enclosing == c;
             f2 = entity_table[f2].details().next_overload)
            own = true;
        if (!own)
            found.ambiguous = false;
    }
    /* [class.member.lookup]: an operator= found in a base class is not a
       declaration of c; one copy and one move assignment operator may be
       defaulted ([class.copy.assign]/2, /3) */
    bool declared_here = false;
    /* [class.copy.assign]/1: "A user-declared copy assignment operator
       X::operator= is a non-static non-template member function": a
       function template named operator= (a name held for [temp]'s rules)
       is neither this one's twin nor in its way */
    if (found.unknown && found.unknown_entity &&
        entity_table[found.unknown_entity].held_by_template &&
        entity_table[found.unknown_entity].enclosing == c)
        found.unknown = false;
    if (found.entity && found.found_in == c) {
        for (EntityIndex f2 = found.entity;
             f2 && entity_table[f2].enclosing == c;
             f2 = entity_table[f2].details().next_overload) {
            if ((!move && copy_assignment_operator(f2, c)) ||
                (move && move_assignment_operator(f2, c)))
                declared_here = true;
        }
    }
    /* [class.copy.assign]/2: assignment operators with different
       ref-qualifiers are distinct overloads: this analysis keeps one record
       of the defaulted ones, all trivial and alike */
    bool by_ref = function_ref != RefQualifier::None;
    /* a copy assignment of the other constness beside the defaulted one:
       both are trivial and alike, the first one's record stands for them */
    if (!move && !by_ref && !found.unknown && !found.ambiguous &&
        x.defaulted_copy_assignment &&
        x.defaulted_copy_assignment_non_const ==
            first.operand.cv().has(cv_const)) {
        /* (the const form takes every argument the other does) */
        entity_table[c].defaulted_copy_assignment_non_const = false;
        return AnalysisResult::WellFormed;
    }
    /* [class.mem]/5: a member shall not be declared twice in the member
       specification (clang's "class member cannot be redeclared") */
    if (!found.unknown && !found.ambiguous && !by_ref && defining_class == c &&
        ((move && x.defaulted_move_assignment) ||
         (!move && x.defaulted_copy_assignment)))
        return ill_formed(n, "a member shall not be declared twice",
                          "class.mem");
    if (found.unknown || found.ambiguous ||
        (!by_ref && (declared_here || (move && x.defaulted_move_assignment) ||
                     (!move && x.defaulted_copy_assignment))))
        return not_supported_because(
            n, "class.mem",
            "a defaulted assignment beside another declaration of that "
            "assignment, or with unknown lookup");
    if (m.exceptions.written &&
        m.exceptions.allows != ExceptionSpecification::Allowance::None)
        entity_table[c].defaulted_member_throws = true;
    if (function_ref != RefQualifier::None)
        entity_table[c].defaulted_assignment_ref_qualified = true;
    if (move) {
        entity_table[c].defaulted_move_assignment = true;
        entity_table.set(entity_table[c], &EntityDetails::defaulted_move_access,
                         access);
    } else {
        entity_table[c].defaulted_copy_assignment = true;
        entity_table[c].defaulted_copy_assignment_non_const =
            !first.operand.cv().has(cv_const);
        entity_table.set(entity_table[c], &EntityDetails::defaulted_copy_access,
                         access);
    }
    return AnalysisResult::WellFormed;
}

/* The expressions of an expression-list, with each pack expansion
   analysed once per element ([temp.variadic]/5).  With `written`, a
   braced-init-list argument is allowed: its meaning is empty and the
   syntax of every argument is appended, for the overload resolution of
   [over.match.ctor] and [over.ics.list] to initialize the parameter from it. */
AnalysisResult SemanticAnalysis::expression_list_meanings(
    SyntaxElement list, OwnedArray<ExpressionMeaning> &out,
    Optional<OwnedArray<SyntaxElement> &> written)
{
    auto items = list.items(SyntaxKind::InitializerList);
    auto end = items.end();
    for (auto i = items.begin(); i != end;) {
        SyntaxElement a = *i;
        ++i;
        if (a.is(SyntaxKind::BracedInitList)) {
            if (!written ||
                (i != end && (*i).is(PreprocessingOpOrPunc::Ellipsis)))
                return not_supported_because(
                    a, "over.match.list",
                    "a braced-init-list argument where none is taken, or "
                    "before an ellipsis");
            out.append(ExpressionMeaning());
            written.value().append(a);
            continue;
        }
        if (a.is(PreprocessingOpOrPunc::Ellipsis))
            return not_supported_because(
                list, "temp.variadic",
                "an ellipsis with no preceding argument");
        bool expands = i != end && (*i).is(PreprocessingOpOrPunc::Ellipsis);
        if (!expands) {
            ExpressionMeaning e;
            /* [over.over]/1: an overload set's name stays the set, which
               each constructor's parameter converts (overload_set_sequence)
               and construct resolves (as call_with) */
            if (!written || !overload_set_operand(a, e)) {
                VTRY(r, expression(a, e));
            }
            out.append(e);
            if (written)
                written.value().append(a);
            continue;
        }
        ++i;
        TokenIndex first = first_token(a);
        TokenIndex last = first + 1;
        if (!a.is_token())
            last = a.end_token();
        uint32_t count = 0;
        if (!expansion_count(first, last, count))
            return not_supported_because(
                list, "temp.variadic",
                "an argument pack expansion whose length is not known");
        for (uint32_t k = 0; k < count; k++) {
            ExpressionMeaning e;
            VTRY(r, expansion_element_expression(a, k, e));
            out.append(e);
            if (written)
                written.value().append(a);
        }
    }
    return AnalysisResult::WellFormed;
}

/* a trivial copy or move constructor that is no entity (a trivial
   implicitly-declared one, or X(X&&) = default) as a candidate of
   [over.match.ctor]/1: void(parameter) with no function to call */
SemanticAnalysis::OverloadCandidate
SemanticAnalysis::trivial_constructor_candidate(QualifiedType parameter)
{
    OverloadCandidate one;
    one.type = QualifiedType::make(
        type_table.function(
            QualifiedType::make(type_table.fundamental(FundamentalType::Void),
                                cv_none),
            {&parameter, 1}, false),
        cv_none);
    return one;
}

/* [dcl.init]/16: a braced-init-list written as an argument in parentheses */
bool SemanticAnalysis::parenthesized_argument(SyntaxElement list) const
{
    TokenIndex before = list.first_token() - 1;
    return tokens[before].kind == TokenKind::OperatorOrPunctuator &&
           preprocessing_op_or_punc_primary(tokens[before].op_or_punc) ==
               PreprocessingOpOrPunc::LeftParenthesis;
}

/*
 * Whether the deleted implicit copy constructor of class c can take part
 * in a construction from these arguments ([over.match.ctor]/1): its one
 * parameter binds a single argument of class c or derived from it
 * ([dcl.init.ref]/5); any other argument only reaches it through a
 * user-defined conversion, which it is not a candidate for
 * ([over.best.ics]/4), and the declared constructors decide.
 */
bool SemanticAnalysis::copy_argument_candidate(
    EntityIndex c, const OwnedArray<ExpressionMeaning> &arguments) const
{
    if (arguments.size() != 1)
        return false;
    const struct Type &t = type_table[arguments[0].type.unqualified()];
    if (t.kind == Type::Kind::Fundamental || t.kind == Type::Kind::Pointer ||
        t.kind == Type::Kind::Enumeration || t.kind == Type::Kind::Array ||
        t.kind == Type::Kind::Function || t.kind == Type::Kind::PointerToMember)
        return false;
    /* anything else not analysed is taken as a candidate */
    if (t.kind != Type::Kind::ClassType)
        return true;
    EntityIndex from = t.entity;
    bool ambiguous = false;
    return from == c || base_step(from, c, ambiguous);
}

/*
 * [dcl.init]/17.6.2: "Otherwise, if the initialization is
 * direct-initialization, or if it is copy-initialization where the
 * cv-unqualified version of the source type is the same class as, or a
 * derived class of, the class of the destination, constructors are
 * considered.  The applicable constructors are enumerated
 * ([over.match.ctor]), and the best one is chosen through overload
 * resolution ([over.match]).  The constructor so selected is called to
 * initialize the object, with the initializer expression or
 * expression-list as its argument(s)."
 *
 * [over.match.ctor]/1: the candidates are the class's constructors and its
 * implicitly-declared copy constructor ([class.copy.ctor]/6), which for a
 * class that declares none copies the object's bytes (copies_bytes).
 */
/* [dcl.init]/8.2: a value-initialization by an X() = default that is not
   public, an entity for its access, zero-initializes the object first (op 1):
   it is not user-provided */
SemanticIndex SemanticAnalysis::mark_value_initialization(SemanticIndex node)
{
    const SemanticNode &made = semantics[node];
    if (made.kind != SemanticNode::Kind::Construct ||
        made.as<SemanticNode::Kind::Construct>().arguments_count())
        return node;
    const Entity &chosen = entity_table[made.entity_b()];
    /* [dcl.init]/8: zero-initialized first unless the default constructor
       is user-provided: X() = default's, and the implicitly-declared one
       of a class without it */
    if (chosen.implicit && !chosen.details().inherited_constructor &&
        !type_table[chosen.type.unqualified()].parameter_count)
        return semantics.with(node,
                              [](SemanticNode &changed) { changed.op = 1; });
    return node;
}

/*
 * [expr.const]/13: an invocation of an immediate constructor outside an
 * immediate function context "shall be a constant expression": its value
 * replaces the construction, as immediate_invocation's does a call's, so
 * the constructor needs no definition at run time.
 */
AnalysisResult
SemanticAnalysis::immediate_construction(SyntaxRef at, QualifiedType type,
                                         InitializedValue &result,
                                         bool into_object)
{
    SemanticIndex data = {};
    Constness c =
        evaluate_variable(type, result.node, semantics[result.node].at, data);
    /* (evaluated without the object it constructs: a value that keeps
       its address, this, would be constant for a static one) */
    if (c == Constness::NotConstant && into_object)
        return not_supported_because(
            at, "expr.const",
            "an immediate construction into an object, evaluated without "
            "it");
    if (c == Constness::NotConstant)
        return immediate_escalation(at,
                                    "an immediate invocation shall be a "
                                    "constant expression",
                                    "expr.const");
    if (c != Constness::Constant)
        return not_supported_because(
            at, "expr.const",
            "an immediate construction that is not evaluated");
    /* (the constructor has no definition at run time: the construction
       is the value it made, stored into the object as a trivial copy
       would be; the object's destructor still runs) */
    if (!data)
        return not_supported_because(
            at, "expr.const",
            "an immediate construction whose value is not kept");
    result.node = data;
    result.evaluation = Constness::Unknown;
    return AnalysisResult::WellFormed;
}

AnalysisResult SemanticAnalysis::construct(
    SyntaxRef at, QualifiedType type, OwnedArray<ExpressionMeaning> &arguments,
    SemanticIndex object, InitializedValue &result, bool copy,
    Optional<const OwnedArray<SyntaxElement> &> written_arguments,
    bool nested_list)
{
    EntityIndex c = type_table[type.unqualified()].entity;
    /* (a copy: instantiating a constructor template can move the table) */
    const Entity x = entity_table[c];
    if (x.kind != Entity::Kind::ClassType)
        return not_supported_because(
            at, "class.pre",
            "a construction of a type that is not known to be a class");
    /* [class.abstract]/2 (Note 3): "no objects of an abstract class can be
       created except as subobjects of a class derived from it" */
    if (abstract_class(type) && !constructing_base) {
        /* [class.abstract]/4's final overrider along every path of a
           virtual base is not what makes the class abstract here */
        if (entity_table[c].details().virtual_base_count)
            return not_supported_because(
                at, "class.abstract",
                "a construction of an abstract class with virtual bases");
        return ill_formed(at,
                          "no objects of an abstract class can be created "
                          "except as subobjects of a class derived from it",
                          "class.abstract");
    }
    /* [class.copy.ctor]/10.1: which construction from arguments the
       deleted implicit copy constructor takes part in (copy elision,
       [dcl.init]/17.6.2's aggregate) is not analysed */
    bool moved = false;
    /* [class.copy.ctor]/8: an xvalue of the class goes to the implicitly
       declared move constructor, which is better than the deleted copy
       constructor ([over.match.best]) */
    if (arguments.size() == 1 &&
        arguments[0].category == ValueCategory::Xvalue &&
        declares_move_constructor(c))
        moved = true;
    /* [over.best.ics]/4: a braced-init-list's elements do not reach a
       class's own constructors' copy by a user-defined conversion, so the
       deleted copy takes no part for a class that is no aggregate */
    bool listed =
        arguments.size() == 1 &&
        type_table[arguments[0].type.unqualified()].kind == Type::Kind::None &&
        !is_aggregate(c);
    /* [over.ics.rank]/3.2.3: an rvalue binds a constructor template's
       forwarding reference better than the deleted X(const X&), which then
       loses (clang's OMPDeclarativeDirective<Decl> moved as a base) */
    if (arguments.size() == 1 &&
        arguments[0].category != ValueCategory::Lvalue &&
        has_user_constructor_template(c))
        moved = true;
    /* (a non-const lvalue binds a constructor template's T& better than the
       deleted X(const X&): overload resolution below tells, cwg535) */
    bool template_may_win = arguments.size() == 1 &&
                            arguments[0].category == ValueCategory::Lvalue &&
                            !arguments[0].type.cv().has(cv_const) &&
                            !arguments[0].type.cv().has(cv_volatile) &&
                            x.details().constructor_templates &&
                            !x.details().constructor_template;
    /* [class.copy.ctor]/7, [dcl.init.ref]/5: the implicit X(const X&)
       binds no volatile glvalue of the class, so for one it is no candidate
       and a user-declared constructor taking a volatile reference is chosen
       by overload resolution below (cwg535: B(volatile A &) for a volatile
       B); an aggregate's other initializations ([dcl.init]/17.6.2.2:
       its elements from a parenthesized list) are not followed here */
    bool volatile_source = arguments.size() == 1 && !is_aggregate(c) &&
                           arguments[0].category != ValueCategory::Prvalue &&
                           arguments[0].type.cv().has(cv_volatile) &&
                           !x.defaulted_move_constructor;
    if (!arguments.empty() && x.implicit_copy_deleted && !moved && !listed &&
        !template_may_win && !volatile_source &&
        !x.defaulted_move_constructor &&
        copy_argument_candidate(c, arguments)) {
        /* (X(const X&) is the candidate for an argument that is not volatile,
           which it does not bind, unless a constructor template binds a
           non-const one better (cwg535); a const lvalue ties, and
           [over.match.best]/2.4 prefers the non-template) */
        bool copy_only = arguments.size() == 1 &&
                         !arguments[0].type.cv().has(cv_volatile) &&
                         (!has_user_constructor_template(c) ||
                          (arguments[0].category == ValueCategory::Lvalue &&
                           arguments[0].type.cv().has(cv_const)));
        /* (C++03: [impl.clang] the class's error, the copy well-formed) */
        if (copy_only && cxx03_copy_used(c))
            return AnalysisResult::WellFormed;
        if (copy_only && arguments[0].category != ValueCategory::Prvalue &&
            arguments[0].type.unqualified() == type.unqualified())
            return ill_formed(at,
                              "the implicitly-declared copy constructor is "
                              "defined as deleted",
                              "class.copy.ctor");
        return not_supported_because(
            at, "class.copy.ctor",
            "a copy using a deleted implicit copy constructor");
    }
    if (arguments.empty() && trivial_defaulted_default_constructor(c)) {
        /* [dcl.init]/8.2: value-initialization of a class with a trivial
           defaulted default constructor zero-initializes the object */
        ExpressionMeaning zero;
        zero.type = QualifiedType::make(type.unqualified(), cv_none);
        zero.category = ValueCategory::Prvalue;
        result.node =
            expression_node(SemanticNode::Kind::Zero, zero, at.first_token());
        result.evaluation = Constness::Constant;
        return AnalysisResult::WellFormed;
    }
    /* [temp.mem]/1: a constructor template only declared is a candidate
       too (member_template_declaration) */
    if (x.details().constructor_template)
        return not_supported_because(
            at, "temp.mem",
            "a construction of a class with a constructor template that is "
            "only declared");
    /* [over.match.ctor]/1: "the candidate functions are all the
       constructors of the class of the object being initialized" */
    OwnedArray<OverloadCandidate> candidates;
    for (EntityIndex k : constructors_of(x)) {
        /* [over.match.ctor]/1: "For copy-initialization (including
           default initialization in the context of copy-initialization),
           the candidate functions are all the converting constructors
           ([class.conv.ctor]) of that class" */
        if ((copy && entity_table[k].explicit_) ||
            entity_table[k].constraint_unsatisfied)
            continue;
        /* [over.match.funcs]/8: "A constructor inherited from class type C
           that has a first parameter of type 'reference to cv1 P' ... is
           excluded from the set of candidate functions when constructing an
           object of type cv2 D if the argument list has exactly one
           argument and C is reference-related to P and P is
           reference-related to D." */
        EntityIndex inherited = entity_table[k].details().inherited_constructor;
        if (inherited && arguments.size() == 1 &&
            type_table[entity_table[k].type.unqualified()].parameter_count) {
            const struct Type &p = type_table
                [type_table.parameters(entity_table[k].type.unqualified())[0]
                     .unqualified()];
            if (p.kind == Type::Kind::LvalueReference ||
                p.kind == Type::Kind::RvalueReference) {
                const struct Type &o = type_table[p.operand.unqualified()];
                EntityIndex from = entity_table[inherited].enclosing;
                bool ambiguous = false;
                if (o.kind == Type::Kind::ClassType &&
                    (o.entity == from ||
                     base_step(o.entity, from, ambiguous)) &&
                    (o.entity == c || base_step(c, o.entity, ambiguous)))
                    continue;
            }
        }
        OverloadCandidate one;
        one.function = k;
        one.type = entity_table[k].type;
        candidates.append(one);
    }
    /* [temp.mem]/1: the constructor templates' specializations */
    size_t templates = candidates.size();
    OwnedArray<uint32_t> first_arguments;
    OwnedArray<TemplateArgument> deduced;
    if (x.details().constructor_templates) {
        /* [temp.deduct.call]/1: a braced-init-list argument deduces from
           its elements */
        OwnedArray<ExpressionMeaning> deducing;
        for (size_t i = 0; i < arguments.size(); i++) {
            ExpressionMeaning e = arguments[i];
            if (written_arguments && i < written_arguments.value().size() &&
                written_arguments.value()[i].is(SyntaxKind::BracedInitList)) {
                VTRY(braced, braced_deduction_elements(
                                 written_arguments.value()[i], e));
            }
            deducing.append(e);
        }
        VTRY(r, constructor_template_candidates(
                    at, c, {deducing.data(), arguments.size()}, copy,
                    candidates, first_arguments, deduced));
    }
    /* the implicitly-declared copy constructor X(const X&)
       ([class.copy.ctor]/6: "If the class definition does not explicitly
       declare a copy constructor, a non-explicit one is declared
       implicitly"), trivial for the members analysis has; a class that
       declares a move constructor has it deleted, and is not told apart */
    bool implicit_copy =
        !x.defaulted_move_constructor || x.defaulted_copy_constructor;
    /* [class.copy.ctor]/11: a trivial copy constructor beside a
       non-trivial move constructor (a user-provided X(X&&) beside
       X(const X&) = default, or the implicit ones of a class with such a
       member) has no entity: it copies the bytes */
    /* ([ext.clang] before C++11 the implicit copy constructor is beside a
       move constructor) */
    bool trivial_copy_beside_move =
        (!copies_bytes(c) && copy_copies_bytes(c)) ||
        !tokens.files.behavior.has(LanguageFeature::RvalueReferences);
    for (EntityIndex k = x.details().first_constructor; k && implicit_copy;
         k = entity_table[k].details().next_constructor)
        if (copy_or_move_constructor(c, k) &&
            /* (one a constrained defaulted constructor superseded) */
            !(entity_table[k].constraint_unsatisfied &&
              (x.defaulted_copy_constructor || x.defaulted_move_constructor)) &&
            !(trivial_copy_beside_move &&
              type_table[type_table
                             .parameters(entity_table[k].type.unqualified())[0]
                             .unqualified()]
                      .kind == Type::Kind::RvalueReference))
            implicit_copy = false;
    size_t implicit_copy_index = SIZE_MAX;
    if (implicit_copy)
        implicit_copy_index = candidates.size();
    if (implicit_copy)
        candidates.append(trivial_constructor_candidate(QualifiedType::make(
            type_table.lvalue_reference_to(
                QualifiedType::make(type.unqualified(), cv_const)),
            cv_none)));
    /* X(X&) = default, trivial (implicit_special_members): it copies the
       bytes */
    size_t nonconst_copy = candidates.size();
    if (x.defaulted_nonconst_copy_constructor)
        candidates.append(trivial_constructor_candidate(QualifiedType::make(
            type_table.lvalue_reference_to(
                QualifiedType::make(type.unqualified(), cv_none)),
            cv_none)));
    /* X(X&&) = default, trivial (implicit_special_members): it copies the
       bytes */
    size_t move = candidates.size();
    if (x.defaulted_move_constructor)
        candidates.append(trivial_constructor_candidate(QualifiedType::make(
            type_table.rvalue_reference_to(
                QualifiedType::make(type.unqualified(), cv_none)),
            cv_none)));
    /* [class.copy.ctor]/8: the implicitly-declared move constructor
       X(X&&), trivial (no entity) when the class copies its bytes, is a
       candidate too: beside a constructor template whose specialization
       takes X&& it wins by [over.match.best]/2.4 (a non-template is better)
       where the copy X(const X&) would lose by [over.ics.rank]/3.2.3 (V8's
       FastZoneVector moving a wasm decoder Value with T{std::move(v)}) */
    size_t implicit_move = SIZE_MAX;
    if (x.details().constructor_templates &&
        trivial_implicit_move_declared(c)) {
        implicit_move = candidates.size();
        candidates.append(trivial_constructor_candidate(QualifiedType::make(
            type_table.rvalue_reference_to(
                QualifiedType::make(type.unqualified(), cv_none)),
            cv_none)));
    }
    size_t best = 0;
    /* [over.best.ics]/4: "when considering the argument of a constructor
       ... that is a candidate by [over.match.copy]", copy-initialization of
       a class by a user-defined conversion, "user-defined conversion
       sequences are not considered" */
    /* (/4's last case: the second phase of [over.match.list] with one
       element that is itself an initializer list) */
    EntityIndex list_class = {};
    if (nested_list)
        list_class = c;
    /* [over.match.ref]/1.1 through [over.match.ctor]: in direct-initialization
       an explicit conversion function binds the copy constructor's reference
       parameter (T(x) of a class with explicit operator const T&).  Tried
       where no constructor takes the argument otherwise */
    bool none_viable = false;
    bool may_convert = !copy && arguments.size() == 1 &&
                       type_table[arguments[0].type.unqualified()].kind ==
                           Type::Kind::ClassType &&
                       arguments[0].type.unqualified() != type.unqualified() &&
                       !same_or_derived_class(arguments[0], c);
    if (may_convert) {
        OwnedArray<ExpressionMeaning> trial;
        for (const ExpressionMeaning &e : arguments)
            trial.append(e);
        VTRY(tried, best_viable_function(at, candidates, none_value, trial,
                                         best, none_viable, true,
                                         written_arguments, list_class));
        if (none_viable) {
            QualifiedType unqualified =
                QualifiedType::make(type.unqualified(), cv_none);
            bool ambiguous = false, unknown = false;
            EntityIndex conv = conversion_function_for(
                arguments[0], unqualified, true, ambiguous, unknown);
            if (conv && entity_table[conv].explicit_ && !ambiguous &&
                !unknown) {
                VTRY_VALUE(converted, conversion_function_call(
                                          at, arguments[0], unqualified, true));
                if (converted &&
                    arguments[0].type.unqualified() == type.unqualified())
                    return construct(at, type, arguments, object, result, copy);
            }
        }
    }
    bool no_viable = false;
    bool try_paren_aggregate =
        !copy && !nested_list &&
        tokens.files.behavior.edition >= StandardEdition::Cplusplus20 &&
        is_aggregate(c) &&
        !(written_arguments && written_arguments.value().size() == 1 &&
          written_arguments.value()[0].is(SyntaxKind::BracedInitList));
    Optional<bool &> no_viable_out;
    if (try_paren_aggregate)
        no_viable_out = no_viable;
    /* ([over.best.ics]/4 keeps user-defined conversions from the
       parameter of a candidate by [over.match.copy] only: copied from the
       class itself or a derived one, the constructors are
       [over.match.ctor]'s, X(XRef) by an operator XRef() of the source,
       auto_ptr's auto_ptr_ref) */
    bool same_class_copy =
        copy && arguments.size() == 1 && same_or_derived_class(arguments[0], c);
    VTRY(resolved,
         best_viable_function(at, candidates, none_value, arguments, best,
                              no_viable_out, !copy || same_class_copy,
                              written_arguments, list_class));
    if (no_viable)
        return parenthesized_aggregate_initialization(at, type, arguments,
                                                      result);
    EntityIndex chosen = candidates[best].function;
    if (TemplateRef g = candidates[best].template_index) {
        /* the chosen specialization's definition ([temp.inst]/4) */
        size_t k = best - templates;
        size_t end = deduced.size();
        if (k + 1 < first_arguments.size())
            end = first_arguments[k + 1];
        VTRY(r, instantiate(at, function_templates[g].entity,
                            deduced.data() + first_arguments[k],
                            static_cast<uint32_t>(end - first_arguments[k]),
                            chosen));
        if (chosen && entity_table[chosen].enclosing != c) {
            VTRY(inherited, inherit_specialization(at, c, chosen));
        }
    }
    if (!chosen && template_may_win && x.implicit_copy_deleted &&
        best == implicit_copy_index)
        return ill_formed(at,
                          "the implicitly-declared copy constructor is "
                          "defined as deleted",
                          "class.copy.ctor");
    if (!chosen) {
        bool nonconst_by_bytes =
            x.defaulted_nonconst_copy_constructor && best == nonconst_copy;
        bool trivial_copy =
            trivial_copy_beside_move && best == implicit_copy_index;
        if (!constructible_trait_depth && !copies_bytes(c) &&
            !nonconst_by_bytes && !trivial_copy &&
            !(x.defaulted_move_constructor && best == move) &&
            best != implicit_move)
            /* [class.copy.ctor]/14: the implicitly-defined copy
               constructor copies each base and member by its own */
            return not_supported_because(
                at, "class.copy.ctor",
                "a copy or move with no chosen constructor of a class that "
                "does not copy its bytes");
        if (written_arguments && !written_arguments.value().empty() &&
            written_arguments.value()[0].is(SyntaxKind::BracedInitList)) {
            /* [over.ics.list]/7, [dcl.init.list]/3: T x({a, b}) and T{{a}}
               (where [over.best.ics]/4 let the resolution accept the copy or
               move constructor only for a list that is the class itself):
               the parameter is copy-list-initialized from the list, and the
               trivial constructor's copy of that temporary is elided into
               the object */
            QualifiedType temporary =
                QualifiedType::make(type.unqualified(), cv_none);
            return list_initialization(written_arguments.value()[0], temporary,
                                       false, result);
        }
        bool ambiguous = false;
        EntityIndex from = type_table[arguments[0].type.unqualified()].entity;
        if (from != c) {
            if (base_step(from, c, ambiguous)) {
                /* its const X& bound to the base class subobject */
                VTRY(r, to_base(at.first_token(), c, arguments[0]));
            } else {
                /* user-defined conversion to c (e.g. Src::operator Dst()) */
                QualifiedType dst =
                    QualifiedType::make(type.unqualified(), cv_none);
                VTRY(r, initialize_with(at, arguments[0], dst, InitForm::Copy)
                            .into(result));
                return AnalysisResult::WellFormed;
            }
        }
        result.evaluation = Constness::Unknown;
        result.value = 0;
        VTRY(r, operand_value(at, arguments[0]));
        result.node = arguments[0].node;
        return AnalysisResult::WellFormed;
    }
    if (!accessible(chosen)) {
        VTRY(denied,
             access_error(at,
                          "a private or protected member's name can be used "
                          "only by members and friends of the class in which "
                          "it is declared",
                          "class.access"));
    }
    /* [dcl.fct.def.delete]/2 */
    VTRY(deleted, deleted_use(at.first_token(), chosen));
    size_t n = arguments.size();
    CheckedSpan<const QualifiedType> p =
        type_table.parameters(entity_table[chosen].type.unqualified());
    OwnedArray<SemanticIndex> nodes;
    for (size_t i = 0; i < n; i++) {
        /* [over.match.ctor]: each parameter copy-initialized from its
           argument ([expr.call]/7) */
        InitializedValue one;
        if (i >= p.size()) {
            /* [expr.call]/12 */
            if (written_arguments &&
                written_arguments.value()[i].is(SyntaxKind::BracedInitList))
                return not_supported_because(
                    at, "expr.call", "a braced list passed for an ellipsis");
            VTRY(read, operand_value(at, arguments[i]));
            VTRY(passed, ellipsis_argument(at, arguments[i], {}));
            one.node = arguments[i].node;
        } else if (written_arguments && written_arguments.value()[i].is(
                                            SyntaxKind::BracedInitList)) {
            /* copy-list-initialization, as a call's argument
               ([dcl.init.list]/3.10 for a reference parameter) */
            QualifiedType pt = p[i];
            VTRY(r, list_initialization(written_arguments.value()[i], pt, false,
                                        one));
        } else if (arguments[i].overload_name && written_arguments &&
                   i < written_arguments.value().size()) {
            /* the overload set resolved for the parameter's type */
            ExpressionMeaning function_value;
            VTRY(targeted, target_expression(written_arguments.value()[i], p[i],
                                             function_value));
            VTRY(initialized,
                 initialize_with(at, function_value, p[i], InitForm::Copy)
                     .into(one));
        } else if (arguments[i].overload_name) {
            return not_supported_because(
                at, "over.over",
                "an overload set argument of a construction not written");
        } else {
            VTRY(r, initialize_with(at, arguments[i], p[i], InitForm::Copy)
                        .into(one));
        }
        nodes.append(one.node);
    }
    /* [dcl.fct.default]/1: the default arguments of the parameters left */
    size_t count =
        type_table[entity_table[chosen].type.unqualified()].parameter_count;
    for (size_t i = n; i < count; i++) {
        const Entity &k = entity_table[chosen];
        bool unknown_here =
            k.unknown_defaults && (!k.details().unknown_defaults_through ||
                                   i < k.details().unknown_defaults_through);
        if (unknown_here || !k.details().first_default ||
            !default_argument_nodes[k.details().first_default + i])
            return not_supported_because(
                at, "dcl.fct.default",
                "a constructor call that needs a default argument that is not "
                "available");
        default_argument_used(
            default_argument_nodes[k.details().first_default + i]);
        nodes.append(bind_call_site(
            default_argument_nodes[k.details().first_default + i],
            at.first_token()));
    }
    ExpressionMeaning made;
    made.type = QualifiedType::make(type.unqualified(), cv_none);
    made.category = ValueCategory::Prvalue;
    made.evaluation = Constness::NotConstant;
    result.evaluation = Constness::NotConstant;
    /* [expr.const]/5.2: a constexpr constructor's invocation is the
       evaluator's (S6), and so is an implicit one's: it is constexpr when
       its definition would satisfy [dcl.constexpr]'s rules
       ([class.copy.ctor]/12), which is not decided here */
    if (entity_table[chosen].constexpr_ || entity_table[chosen].implicit) {
        made.evaluation = Constness::Unknown;
        result.evaluation = Constness::Unknown;
        constexpr_calls++;
    }
    result.value = 0;
    VTRY(du, diagnose_if_call(at.first_token(), chosen, nodes.data(),
                              nodes.size()));
    /* an immediate construction is a value, not constructed into object:
       only a caller that stores the value can take it */
    bool immediate = entity_table[chosen].immediate && !unevaluated &&
                     !immediate_function_context();
    bool into_object = immediate && object;
    if (into_object) {
        if (!immediate_value_stored)
            return not_supported_because(at, "expr.const",
                                         "an immediate construction into an "
                                         "object");
        object = {};
    }
    result.node = expression_node(SemanticNode::Kind::Construct, made,
                                  at.first_token(), object, chosen.index());
    if (!nodes.empty()) {
        semantics.set_list(result.node, {&nodes[0], nodes.size()});
    }
    if (immediate)
        return immediate_construction(at, made.type, result, into_object);
    return AnalysisResult::WellFormed;
}

/*
 * [class.base.init]/1: "In the definition of a constructor for a class,
 * initializers for direct and virtual base class subobjects and non-static
 * data members can be specified by a ctor-initializer"; /2: "Lookup for an
 * unqualified name in a mem-initializer-id ignores the constructor's
 * function parameter scope. ... Unless the mem-initializer-id names the
 * constructor's class, a non-static data member of the constructor's
 * class, or a direct or virtual base of that class, the mem-initializer is
 * ill-formed."  /3: "A mem-initializer-list can initialize a base class
 * using any class-or-decltype that denotes that base class type."  /7:
 * "The expression-list or braced-init-list in a mem-initializer is used to
 * initialize the designated subobject ... according to the initialization
 * rules of [dcl.init] for direct-initialization."  /13: "(13.3) Then,
 * non-static data members are initialized in the order they were declared
 * in the class definition (again regardless of the order of the
 * mem-initializers)."  /9: a member not named is default-initialized: no
 * initialization for the members analysis has.
 */
AnalysisResult SemanticAnalysis::ctor_initializer(
    SyntaxElement list, SemanticIndex &built,
    Optional<const struct InheritedCall &> inherited)
{
    EntityIndex c = current_class();
    TokenIndex at = current_declaration.first_token();
    if (defining_defaulted_member)
        at = default_constructor_location(function_state.function, at);
    OwnedArray<SyntaxElement> items;
    OwnedArray<bool> item_expands;
    OwnedArray<SyntaxElement> mem_list;
    if (list)
        for (SyntaxElement part : list.elements())
            mem_list.append(part);
    for (SyntaxElement item : mem_list) {
        if (item.is(SyntaxKind::MemInitializerList)) {
            for (SyntaxElement one : item.elements()) {
                if (one.is(SyntaxKind::MemInitializer)) {
                    items.append(one);
                    item_expands.append(false);
                } else if (one.is(PreprocessingOpOrPunc::Ellipsis) &&
                           !item_expands.empty()) {
                    item_expands[item_expands.size() - 1] = true;
                } else if (!one.is(PreprocessingOpOrPunc::Comma)) {
                    return not_supported_because(
                        list, "class.base.init",
                        "a mem-initializer-list element that is no "
                        "mem-initializer, ellipsis or comma");
                }
            }
        } else if (item.is(SyntaxKind::MemInitializer)) {
            items.append(item);
            item_expands.append(false);
        } else if (item.is(PreprocessingOpOrPunc::Ellipsis) &&
                   !item_expands.empty()) {
            item_expands[item_expands.size() - 1] = true;
        }
    }
    /* [class.base.init]/6: a delegating constructor (the sole mem-initializer
       names the constructor's own class) */
    SyntaxElement sole, sole_id;
    if (items.size() == 1 && !item_expands[0] && items[0].size() >= 2) {
        sole = items[0];
        sole_id = first_element(sole.elements());
    }
    bool delegating_item =
        sole_id && sole_id.is_identifier() &&
        tokens.identifier(sole_id.token()) == entity_table[c].name;
    TokenIndex delegating_id = {};
    if (sole && !delegating_item && sole_id.is_identifier()) {
        /* [class.base.init]/3: the class may be named by any name that
           denotes it, a typedef-name (ICU's `using UNF = ...; : UNF(x)`)
           included, unless a member of that name hides it */
        uint32_t name = tokens.identifier(sole_id.token());
        EntityIndex found = declared_in(c, name, LookupFilter::Any);
        if (!found)
            found = with_value(current_scope, c, [&] { return lookup(name); });
        if (found && entity_table[found].kind == Entity::Kind::TypedefName) {
            const struct Type &alias =
                type_table[entity_table[found].type.unqualified()];
            delegating_item =
                alias.kind == Type::Kind::ClassType && alias.entity == c;
        }
    }
    if (sole && !delegating_item &&
        sole_id.is(SyntaxKind::SimpleTemplateId, SyntaxKind::ClassOrDecltype)) {
        /* (the class sole_id by its template-id, numpunct_byname<char>(...)
           in numpunct_byname<char>'s constructor: the same type) */
        EntityIndex named_class = {};
        VTRY(r, base_class_name(sole_id, sole, named_class, delegating_id));
        delegating_item = named_class == c;
    }
    if (delegating_item) {
        if (function_state.function)
            entity_table[function_state.function].delegating = true;
        SyntaxElement item = sole;
        TokenIndex id = delegating_id;
        if (sole_id.is_identifier())
            id = sole_id.token();
        OwnedArray<ExpressionMeaning> arguments;
        OwnedArray<SyntaxElement> listed_arguments;
        InitializedValue value;
        SyntaxElement braced = InitializerParts::after(item, 1).braced_list();
        /* ([class.abstract]/2: the delegation initializes the object under
           construction, which an abstract class's constructor has: no
           object of the class is created) */
        if (braced) {
            ScopedValue<bool> delegating(constructing_base, true);
            VTRY(r, list_initialization(braced, entity_table[c].type, true,
                                        value));
        } else {
            if (item.size() == 4) {
                VTRY(r,
                     expression_list_meanings(first_element(item.elements(2)),
                                              arguments, listed_arguments));
            } else if (item.size() != 3) {
                return not_supported_because(
                    item, "class.base.init",
                    "a delegating mem-initializer of an unhandled form");
            }
            ScopedValue<bool> delegating(constructing_base, true);
            VTRY(r, construct(item, entity_table[c].type, arguments, {}, value,
                              false, listed_arguments));
        }
        ExpressionMeaning ptr;
        VTRY(pointed, this_pointer(id, ptr));
        ExpressionMeaning self;
        self.type = entity_table[c].type;
        self.category = ValueCategory::Lvalue;
        self.evaluation = Constness::NotConstant;
        self.node = expression_node(SemanticNode::Kind::Indirection, self, id,
                                    ptr.node);
        if (semantics[value.node].kind == SemanticNode::Kind::Construct &&
            !semantics[value.node]
                 .as<SemanticNode::Kind::Construct>()
                 .object()) {
            value.node = semantics.with(value.node, [&](SemanticNode &changed) {
                changed.edit<SemanticNode::Kind::Construct>().set_object(
                    self.node);
            });
            built = statement_node(SemanticNode::Kind::ExpressionStatement, id,
                                   value.node);
            return AnalysisResult::WellFormed;
        }
        if (semantics[value.node].type.unqualified() ==
            entity_table[c].type.unqualified()) {
            SemanticIndex copy = expression_node(
                SemanticNode::Kind::Assignment, self, id, self.node, value.node,
                PreprocessingOpOrPunc::Equal);
            built = statement_node(SemanticNode::Kind::ExpressionStatement, id,
                                   copy);
            return AnalysisResult::WellFormed;
        }
        return not_supported_because(
            item, "class.base.init",
            "a delegating initialization that is not a constructor call");
    }
    /* [class.base.init]/13: "(13.2) Then, direct base classes are
       initialized in declaration order as they appear in the
       base-specifier-list ... (13.3) Then, non-static data members are
       initialized in the order they were declared": the subobjects in that
       order */
    OwnedArray<EntityIndex> subobjects;
    construction_order(c, subobjects);
    uint32_t base_count = 0;
    for (EntityIndex e : subobjects)
        if (entity_table[e].base_subobject)
            base_count++;
    OwnedArray<SemanticIndex> initialized;
    initialized.resize(subobjects.size());
    for (SemanticIndex &i : initialized)
        i = {};
    /* [class.base.init]/2: the distinct members of an anonymous struct
       share its unnamed object's slot: their initializations are collected,
       and run with those of the members not named (below) */
    OwnedArray<DesignatedInitialization> designated;
    EntityIndex designated_member = {};
    auto set_slot = [&](size_t slot, TokenIndex where,
                        SemanticIndex statement) {
        if (designated_member && designated_member != subobjects[slot])
            designated.append(
                {.member = designated_member, .statement = statement});
        if (!initialized[slot]) {
            initialized[slot] = statement;
            return;
        }
        OwnedArray<SemanticIndex> both;
        both.append(initialized[slot]);
        both.append(statement);
        initialized[slot] = block_statement(where, both);
    };
    for (size_t idx = 0; idx < items.size(); idx++) {
        SyntaxElement item = items[idx];
        /* mem-initializer-id ( expression-list_opt ) or braced-init-list */
        InitializerParts written = InitializerParts::after(item, 1);
        if (!item.size())
            return not_supported_because(item, "class.base.init",
                                         "an empty mem-initializer");
        uint32_t times = 1;
        if (item_expands[idx]) {
            if (!expansion_count(item.first_token(), item.end_token(), times))
                return not_supported_because(item, "temp.variadic",
                                             "a mem-initializer pack expansion "
                                             "whose length is not known");
        }
        for (uint32_t exp_k = 0; exp_k < times; exp_k++) {
            ExpansionScope scope(*this, item_expands[idx], exp_k);
            TokenIndex id = {};
            uint32_t name = 0;
            EntityIndex e = {};
            /* a class-or-decltype with a nested-name-specifier: the class it
           names ([basic.lookup.qual]) */
            EntityIndex qualified_class = {};
            SyntaxElement written_id = first_element(item.elements());
            if (written_id.is(SyntaxKind::SimpleTemplateId,
                              SyntaxKind::ClassOrDecltype)) {
                /* [class.base.init]/3: a base class named by its type. */
                VTRY(r, base_class_name(written_id, item, qualified_class, id));
                if (qualified_class == c)
                    return not_supported_because(
                        item, "class.base.init",
                        "a base-class mem-initializer that names the "
                        "constructor's own class");
                name = tokens.identifier(id);
            } else {
                if (!written_id.is_identifier())
                    return not_supported_because(item, "class.base.init",
                                                 "a mem-initializer-id that is "
                                                 "no identifier or class name");
                id = written_id.token();
                name = tokens.identifier(id);
                if (name == entity_table[c].name)
                    /* [class.base.init]/6: a delegating constructor */
                    return ill_formed(item,
                                      "a mem-initializer that designates the "
                                      "constructor's class shall be the only "
                                      "mem-initializer",
                                      "class.base.init");
                /* ([temp.variadic]/7: in a pack expansion a base pack's
                   name is its element) */
                e = declared_in(c, name, LookupFilter::Any);
            }
            EntityIndex found_name = e;
            EntityIndex named_base = {};
            if (e && entity_table[e].kind == Entity::Kind::TypedefName)
                e = {};
            if (!e) {
                /* [class.base.init]/3: "A mem-initializer-list can initialize
               a base class using any class-or-decltype that denotes that
               base class type" */
                EntityIndex base = qualified_class;
                if (!base) {
                    if (!found_name) {
                        /* [class.base.init]/2: skip the parameter scope. */
                        found_name = with_value(current_scope, c,
                                                [&] { return lookup(name); });
                        /* a constructor template's own type parameter
                           ([temp.local]), which no class scope holds */
                        EntityIndex own = {};
                        if (!found_name)
                            own = lookup(name);
                        if (own &&
                            entity_table[own].kind == Entity::Kind::TypedefName)
                            found_name = own;
                    }
                    base = found_name;
                }
                if (base &&
                    entity_table[base].kind == Entity::Kind::TypedefName) {
                    const struct Type &alias =
                        type_table[entity_table[base].type.unqualified()];
                    base = {};
                    if (alias.kind == Type::Kind::ClassType)
                        base = alias.entity;
                }
                named_base = base;
                for (uint32_t i = 0;
                     base && i < entity_table[c].details().base_count; i++) {
                    EntityIndex b =
                        class_bases[entity_table[c].details().first_base + i];
                    if (entity_table[b].type.unqualified() ==
                        entity_table[base].type.unqualified())
                        e = b;
                }
                /* [class.base.init]/2: "If a mem-initializer-id is
                   ambiguous because it designates both a direct non-virtual
                   base class and an inherited virtual base class, the
                   mem-initializer is ill-formed." */
                if (e && !entity_table[e].virtual_base &&
                    virtual_base_of(c, base))
                    return ill_formed_at_token(
                        id,
                        "if a mem-initializer-id is ambiguous because it "
                        "designates both a direct non-virtual base class and "
                        "an inherited virtual base class, the "
                        "mem-initializer is ill-formed",
                        "class.base.init");
                /* [class.base.init]/2: "a direct or virtual base" */
                if (!e && base &&
                    entity_table[base].kind == Entity::Kind::ClassType)
                    e = virtual_base_of(c, base);
                if (!e && base &&
                    entity_table[base].kind == Entity::Kind::ClassType) {
                    bool ambiguous = false;
                    if (base_step(c, base, ambiguous))
                        return ill_formed_at_token(
                            id,
                            "a mem-initializer-id shall name a direct or "
                            "virtual base of the constructor's class",
                            "class.base.init");
                }
            }
            if (!e || entity_table[e].kind != Entity::Kind::Variable ||
                !entity_table[e].nonstatic_member) {
                if (e && entity_table[e].kind == Entity::Kind::None)
                    return not_supported_because(
                        item, "over",
                        "a mem-initializer naming a member whose declaration "
                        "was not analysed");
                /* [class.base.init]/2: a complete class that is no base,
                   in a class that is no template's */
                /* (named by its own name: an alias is not judged) */
                /* (a specialization only named is defined here,
                   [temp.inst]/2) */
                if (!e && named_base && !templated_class(c) &&
                    entity_table[named_base].kind == Entity::Kind::ClassType)
                    require_complete(named_base);
                /* [class.base.init]/2: an alias of what is no class names
                   no base */
                if (!e && !named_base && found_name && !templated_class(c) &&
                    entity_table[found_name].kind ==
                        Entity::Kind::TypedefName &&
                    type_table[entity_table[found_name].type.unqualified()]
                            .kind == Type::Kind::Fundamental)
                    return ill_formed_at_token(
                        id, "a mem-initializer-id shall name a class",
                        "class.base.init");
                if (!e && named_base && entity_table[named_base].name == name &&
                    entity_table[named_base].kind == Entity::Kind::ClassType &&
                    entity_table[named_base].defined && !templated_class(c) &&
                    !depends_on_template_parameter(
                        entity_table[named_base].type))
                    return ill_formed_at_token(
                        id,
                        "a mem-initializer-id shall name a direct or virtual "
                        "base of the constructor's class",
                        "class.base.init");
                /* [class.base.init]/2: a non-static data member of a
                   base class is neither one of the constructor's class
                   nor a base */
                if (!e && !qualified_class && found_name &&
                    !templated_class(c) &&
                    entity_table[found_name].kind == Entity::Kind::Variable &&
                    entity_table[found_name].nonstatic_member &&
                    entity_table[found_name].enclosing != c &&
                    is_class_entity(entity_table[found_name].enclosing) &&
                    !entity_table[entity_table[found_name].enclosing]
                         .details()
                         .anonymous_object)
                    return ill_formed_at_token(
                        id,
                        "a mem-initializer-id shall name a non-static data "
                        "member of the constructor's class, not one of its "
                        "base",
                        "class.base.init");
                if (!e && (qualified_class || found_name))
                    /* a name of an enclosing scope */
                    return not_supported_because(
                        item, "class.base.init",
                        "a mem-initializer naming something found that is no "
                        "member or base of the class");
                /* (in an instantiation, one the template's definition
                   reported, undeclared_mem_initializer_ids: [impl.clang]
                   the constructor is invalid there, not again here) */
                if (instantiation_depth && reported_at_definition(id))
                    return AnalysisResult::WellFormed;
                return ill_formed_at_token(
                    id,
                    "unless the mem-initializer-id names "
                    "the constructor's class, a "
                    "non-static data member of the "
                    "constructor's class, or a direct or "
                    "virtual base of that class, the "
                    "mem-initializer is ill-formed",
                    "class.base.init");
            }
            /* [class.base.init]/2: a member of an anonymous union
           ([class.union.anon]) is initialized in its unnamed object */
            designated_member = e;
            EntityIndex target = e;
            while (EntityIndex anon =
                       entity_table[entity_table[target].enclosing]
                           .details()
                           .anonymous_object)
                target = anon;
            size_t slot = 0;
            while (slot < subobjects.size() && subobjects[slot] != target)
                slot++;
            if (slot == subobjects.size())
                return not_supported_because(
                    item, "class.base.init",
                    "a mem-initializer for a member that is no subobject the "
                    "constructor initializes");
            /* [class.base.init]/4: "if a mem-initializer-id designates the
           same member or base class more than once, the program is
           ill-formed" (clang's "multiple initializations"); an anonymous
           struct's distinct members share one unnamed object */
            if (initialized[slot] &&
                (target == e || entity_table[entity_table[e].enclosing].union_))
                return ill_formed_at_token(
                    id,
                    "a mem-initializer-list shall not "
                    "designate the same member more than "
                    "once",
                    "class.base.init");
            QualifiedType type = entity_table[e].type;
            /* a copy: subobject and the initializer add types, which may move
           type_table's */
            const struct Type record = type_table[type.unqualified()];
            /* [class.base.init]/7: an array member can be initialized
               by a braced-init-list, using the ordinary array rules. */
            /* [dcl.init]/17: or by () where value-initialization of the
               elements is zero-initialization (they are no classes) */
            if (record.kind == Type::Kind::Array && !written.braced_list()) {
                QualifiedType element = type;
                while (type_table[element.unqualified()].kind ==
                       Type::Kind::Array)
                    element = type_table[element.unqualified()].operand;
                if (!written || written.list ||
                    type_table[element.unqualified()].kind ==
                        Type::Kind::ClassType)
                    return not_supported_because(
                        item, "class.base.init",
                        "an array member initializer that is not a "
                        "braced-init-list or () of scalars");
            }
            ExpressionMeaning object;
            VTRY(r, subobject(id, e, object));
            /* [impl.clang] a union's variant members are no potentially
               constructed subobjects ([class.base.init]/12), but clang
               uses the destructor of the one a mem-initializer
               initializes: a deleted one is an error ("attempt to use a
               deleted function") */
            if (entity_table[c].union_) {
                EntityIndex k = element_class(type);
                if (k && entity_table[k].kind == Entity::Kind::ClassType &&
                    destructor_deleted(k))
                    return ill_formed_at_token(
                        id,
                        "the destructor of a union member a mem-initializer "
                        "initializes is used and it is deleted",
                        "class.base.init");
            }
            if (record.kind == Type::Kind::ClassType &&
                has_constructors(record.entity)) {
                /* [class.base.init]/7: direct-initialization: a constructor */
                OwnedArray<ExpressionMeaning> arguments;
                OwnedArray<SyntaxElement> listed_arguments;
                SyntaxElement braced = written.braced_list();
                if (!braced && written.list &&
                    written.list.is(SyntaxKind::BracedInitList)) {
                    bool use_list = is_aggregate(record.entity);
                    /* (a constructor template may take the list too) */
                    if (!use_list && !entity_table[record.entity]
                                          .details()
                                          .constructor_templates) {
                        /* m({a, b}) where the class has no 1-parameter
                           non-copy/move constructor initializes via its
                           implicit copy/move constructor from {a, b} */
                        use_list = true;
                        for (EntityIndex cf : constructors_of(record.entity)) {
                            if (entity_table[cf].implicit)
                                continue;
                            uint32_t np =
                                type_table[entity_table[cf].type.unqualified()]
                                    .parameter_count;
                            if (np == 1) {
                                use_list = false;
                                break;
                            }
                        }
                    }
                    if (use_list)
                        braced = written.list;
                }
                if (written.list && !braced)
                    r = expression_list_meanings(written.list, arguments,
                                                 listed_arguments);
                else if (braced) {
                    bool base = entity_table[e].base_subobject;
                    InitializedValue listed;
                    r = with_value(constructing_base, base, [&] {
                        return list_initialization(braced, type, true, listed);
                    });
                    if (r != AnalysisResult::WellFormed)
                        return r;
                    if (semantics[listed.node].kind ==
                            SemanticNode::Kind::Construct &&
                        !semantics[listed.node]
                             .as<SemanticNode::Kind::Construct>()
                             .object()) {
                        listed.node = semantics.with(
                            listed.node, [&](SemanticNode &changed) {
                                changed.edit<SemanticNode::Kind::Construct>()
                                    .set_object(object.node);
                            });
                        set_slot(slot, id,
                                 statement_node(
                                     SemanticNode::Kind::ExpressionStatement,
                                     id, listed.node));
                        if (entity_table[e].virtual_base)
                            initialized[slot] =
                                complete_object(initialized[slot]);
                        continue;
                    }
                    /* [class.copy.elision]/1.3: a prvalue of the member's
                       class in braces (m{make()}) is the member itself, as
                       one in parentheses below */
                    const SemanticNode &element = semantics[listed.node];
                    if (!base &&
                        element.kind != SemanticNode::Kind::InitializerList &&
                        element.kind != SemanticNode::Kind::Zero &&
                        element.kind != SemanticNode::Kind::Construct &&
                        element.category == ValueCategory::Prvalue &&
                        element.type.unqualified() == type.unqualified()) {
                        set_slot(slot, id,
                                 subobject_store(object, type, id, listed.node,
                                                 true));
                        continue;
                    }
                    /* [dcl.init.list]/3.4: store the value of an aggregate
                       member. A base's tail padding can hold derived members. */
                    bool stored =
                        aggregate_value_stored(record.entity, listed.node);
                    /* (an aggregate base's bytes are stored whole where
                       it has no tail padding another subobject may use,
                       and else member by member) */
                    if (base) {
                        require_complete(record.entity);
                        stored =
                            stored && is_aggregate(record.entity) &&
                            entity_table[record.entity].details().data_size ==
                                entity_table[record.entity].details().size;
                    }
                    if (!stored && !aggregate_built_in_place(listed.node))
                        return not_supported_because(
                            item, "class.base.init",
                            "a braced initializer whose value cannot be stored "
                            "in the base or member");
                    set_slot(slot, id,
                             subobject_store(object, type, id, listed.node,
                                             !stored));
                    continue;
                } else if (!written)
                    return not_supported_because(
                        item, "class.base.init",
                        "a mem-initializer with neither parentheses contents "
                        "nor braces that is not handled");
                if (r != AnalysisResult::WellFormed)
                    return r;
                if (!entity_table[e].base_subobject && arguments.size() == 1 &&
                    !listed_arguments[0].is(SyntaxKind::BracedInitList) &&
                    type_table[arguments[0].type.unqualified()].kind ==
                        Type::Kind::ClassType &&
                    arguments[0].type.unqualified() != type.unqualified()) {
                    QualifiedType unqualified =
                        QualifiedType::make(type.unqualified(), cv_none);
                    bool ambiguous = false, unknown = false;
                    EntityIndex conv = conversion_function_for(
                        arguments[0], unqualified, true, ambiguous, unknown);
                    if (conv && entity_table[conv].explicit_ && !ambiguous &&
                        !unknown) {
                        VTRY(conversion,
                             conversion_function_call(item, arguments[0],
                                                      unqualified, true)
                                 .result());
                    }
                }
                /* [dcl.init]/17.6.1: a member initialized from a prvalue of
               its class is that object, no constructor called: only one
               whose class copies its bytes is analysed (below) */
                bool elided =
                    !entity_table[e].base_subobject && arguments.size() == 1 &&
                    !listed_arguments[0].is(SyntaxKind::BracedInitList) &&
                    arguments[0].category == ValueCategory::Prvalue &&
                    arguments[0].type.unqualified() == type.unqualified();
                InitializedValue value;
                if (elided) {
                    /* [class.copy.elision]/1.3 ([dcl.init]/17.6.1): the
                       prvalue initializes the member itself, whatever its
                       copy and move constructors do (as a variable's
                       initializer, initialize_with), also for a trivially
                       copyable class with a user-provided constructor */
                    VTRY(rv, initialize_with(item, arguments[0], type,
                                             InitForm::Direct)
                                 .into(value));
                    set_slot(
                        slot, id,
                        subobject_store(object, type, id, value.node, true));
                    continue;
                }
                constructing_base = entity_table[e].base_subobject;
                {
                    ScopedValue<bool> stored(immediate_value_stored, true);
                    r = construct(item, type, arguments, object.node, value,
                                  false, listed_arguments);
                }
                constructing_base = false;
                if (r != AnalysisResult::WellFormed)
                    return r;
                if (arguments.empty())
                    value.node = mark_value_initialization(value.node);
                if (semantics[value.node].kind !=
                    SemanticNode::Kind::Construct) {
                    /* [class.copy.ctor]/14: the implicit copy constructor of a
                       class that copies its bytes (construct gave the
                       argument's value): stored as for a member with no
                       constructors; lowering copies only data_size bytes for
                       a class with tail padding so derived members in the
                       base's tail padding are not overwritten */
                    require_complete(record.entity);
                    set_slot(slot, id,
                             subobject_store(object, type, id, value.node));
                    continue;
                }
                if (elided)
                    /* (the copy or move constructor of the class is called:
                   [class.copy.elision]/1 calls none) */
                    return not_supported_because(
                        item, "class.copy.elision",
                        "a mem-initializer where copy elision applies");
                set_slot(slot, id,
                         statement_node(SemanticNode::Kind::ExpressionStatement,
                                        id, value.node));
                if (entity_table[e].virtual_base)
                    initialized[slot] = complete_object(initialized[slot]);
                continue;
            }
            InitializedValue value;
            if (SyntaxElement braced = written.braced_list()) {
                r = list_initialization(braced, type, true, value);
            } else if (written && !written.list &&
                       entity_table[e].base_subobject &&
                       entity_table[e].field == UINT32_MAX) {
                /* ( ) of an empty base: no byte to zero */
                continue;
            } else if (written && !written.list) {
                /* ( ): value-initialization ([dcl.init]/11): zero for the
               members analysis has */
                ExpressionMeaning zero;
                zero.type = QualifiedType::make(type.unqualified(), cv_none);
                zero.evaluation = Constness::Constant;
                value.node = expression_node(SemanticNode::Kind::Zero, zero,
                                             first_token(item));
            } else if (written.list) {
                SyntaxElement init = written.list;
                if (init.is(SyntaxKind::InitializerList)) {
                    if (has_pack_expansion(init)) {
                        OwnedArray<ExpressionMeaning> expanded;
                        VTRY(re, expression_list_meanings(init, expanded));
                        if (expanded.empty() &&
                            entity_table[e].base_subobject &&
                            entity_table[e].field == UINT32_MAX)
                            continue; /* as ( ) of an empty base */
                        if (expanded.empty()) {
                            /* as ( ): value-initialization */
                            ExpressionMeaning zero;
                            zero.type = QualifiedType::make(type.unqualified(),
                                                            cv_none);
                            zero.evaluation = Constness::Constant;
                            value.node =
                                expression_node(SemanticNode::Kind::Zero, zero,
                                                first_token(item));
                        } else if (expanded.size() == 1 &&
                                   !entity_table[e].base_subobject) {
                            r = initialize_with(item, expanded[0], type,
                                                InitForm::Direct)
                                    .into(value);
                        } else {
                            return not_supported_because(
                                item, "temp.variadic",
                                "a pack expansion inside the expression-list "
                                "of a member initializer");
                        }
                    } else if (record.kind != Type::Kind::ClassType) {
                        return ill_formed(
                            item,
                            "if the entity being initialized does "
                            "not have class type, the "
                            "expression-list in a parenthesized "
                            "initializer shall be a single "
                            "expression",
                            "dcl.init");
                    } else {
                        return not_supported_because(
                            item, "dcl.init",
                            "a parenthesized list of several expressions for a "
                            "class member");
                    }
                } else if (entity_table[e].base_subobject &&
                           entity_table[e].field == UINT32_MAX) {
                    /* an empty base ([class.derived]/4: no field) copied
                       from an expression (json's basic_json(const
                       basic_json &other) : json_base_class_t(other)): its
                       implicit copy constructor copies no byte
                       ([class.copy.ctor]/14), the expression is evaluated
                       for its effects */
                    VTRY(rb, initialize_from(item, init, type, InitForm::Direct,
                                             value));
                    set_slot(
                        slot, id,
                        statement_node(SemanticNode::Kind::ExpressionStatement,
                                       id, value.node));
                    continue;
                } else if (entity_table[e].base_subobject &&
                           init.is(SyntaxKind::BracedInitList)) {
                    /* [class.base.init]/7 with [dcl.init]/16: B({...}) of
                       a base with no constructors (libjpeg's
                       jpeg_error_mgr): the temporary the list makes is
                       the base, as for B{...} */
                    r = list_initialization(init, type, true, value);
                } else if (entity_table[e].base_subobject) {
                    /* a base without constructors copied from an expression
                   of its own class (a closure type's, absl::Overload):
                   its bytes, where it has no tail padding a later member
                   may use; from another class (a derived one) not
                   analysed */
                    ExpressionMeaning source;
                    VTRY(read, expression(init, source));
                    /* (of a class derived from the base: its base class
                       subobject, [over.match.ctor] picking the implicit
                       copy constructor, [conv.ptr]/3 (CodeGenFunction's
                       CodeGenTypeCache(cgm), cgm a CodeGenModule)) */
                    if (record.kind == Type::Kind::ClassType &&
                        source.category != ValueCategory::Prvalue &&
                        source.type.unqualified() != type.unqualified() &&
                        type_table[source.type.unqualified()].kind ==
                            Type::Kind::ClassType &&
                        derived_from(
                            type_table[source.type.unqualified()].entity,
                            record.entity))
                        VTRY_SET(read, to_base(first_token(init), record.entity,
                                               source));
                    const Entity &base = entity_table[record.entity];
                    if (record.kind != Type::Kind::ClassType ||
                        source.type.unqualified() != type.unqualified() ||
                        !copies_bytes(record.entity) ||
                        base.details().data_size != base.object_size())
                        return not_supported_because(
                            item, "class.base.init",
                            "a base class initialized from a single "
                            "expression that is not a constructor call");
                    r = initialize_with(item, source, type, InitForm::Direct)
                            .into(value);
                } else {
                    r = initialize_from(item, init, type, InitForm::Direct,
                                        value);
                }
            } else {
                return not_supported_because(
                    item, "class.base.init",
                    "a mem-initializer of an unhandled form");
            }
            if (r != AnalysisResult::WellFormed)
                return r;
            /* [class.base.init]/8: "A temporary expression bound to a
               reference member in a mem-initializer is ill-formed" */
            if ((record.kind == Type::Kind::LvalueReference ||
                 record.kind == Type::Kind::RvalueReference) &&
                value.node &&
                semantics[value.node].kind ==
                    SemanticNode::Kind::BindReference &&
                semantics[value.node].category == ValueCategory::Prvalue)
                return ill_formed(item,
                                  "a temporary expression bound to a "
                                  "reference member in a mem-initializer is "
                                  "ill-formed",
                                  "class.base.init");
            /* the member's initialization: its bytes, stored as by an
           assignment to (*this).member */
            set_slot(slot, id, subobject_store(object, type, id, value.node));
        }
    }
    /* [class.base.init]/9, /13.3: an anonymous object with designated
       members: those and the default initialization of the others, in
       declaration order */
    for (size_t i = 0; i < subobjects.size(); i++) {
        const struct Type &record =
            type_table[entity_table[subobjects[i]].type.unqualified()];
        if (!initialized[i] || record.kind != Type::Kind::ClassType ||
            entity_table[record.entity].details().anonymous_object !=
                subobjects[i])
            continue;
        VTRY(r, anonymous_member_initializers(at, record.entity, designated,
                                              initialized[i]));
    }
    /* [class.base.init]/9: "In a non-delegating constructor, if a given
       potentially constructed subobject is not designated by a
       mem-initializer-id ... (9.3) otherwise, the entity is
       default-initialized ([dcl.init])": [dcl.init]/7.1, a class's default
       constructor */
    /* (9.1) a default member initializer of a variant member is used only
       when "no other variant member of the union is designated by a
       mem-initializer-id"; (9.2) otherwise "if the entity is an anonymous
       union or a variant member, no initialization is performed" */
    bool union_member_designated = false;
    if (entity_table[c].union_)
        for (size_t i = 0; i < subobjects.size(); i++)
            if (initialized[i])
                union_member_designated = true;
    /* (9.1) the variant member with a default member initializer is the
       one initialized; (9.2) no other variant member is */
    size_t union_default = subobjects.size();
    if (entity_table[c].union_ && !union_member_designated)
        for (size_t i = subobjects.size(); i-- > 0;)
            if (entity_table[subobjects[i]].details().default_initializer) {
                union_default = i;
                union_member_designated = true;
            }
    /* (9.2) a variant member that is neither designated nor has a default
       member initializer: "no initialization is performed" */
    if (entity_table[c].union_)
        union_member_designated = true;
    for (size_t i = 0; i < subobjects.size(); i++) {
        if (initialized[i])
            continue;
        if (union_member_designated && i != union_default)
            continue;
        Optional<const DynamicClass &> dynamic = dynamic_of(c);
        if (entity_table[subobjects[i]].virtual_base && dynamic &&
            dynamic->abstract)
            /* [class.base.init]/9 (Note): "An abstract class is never a
               most derived class, thus its constructors never initialize
               virtual base classes" */
            continue;
        if (inherited && subobjects[i] == inherited.value().base) {
            /* [class.inhctor.init]/1: the base the constructor was
               inherited from, initialized by it */
            VTRY(r, inherited_base_construct(at, inherited.value(),
                                             subobjects[i], initialized[i]));
            continue;
        }
        if (entity_table[subobjects[i]].details().default_initializer) {
            /* (9.1) "if the entity is a non-static data member that has a
               default member initializer ([class.mem]) and either ... the
               constructor's class is not a union ... the entity is
               initialized from its default member initializer as
               specified in [dcl.init]" */
            VTRY(r,
                 default_member_initializer(at, subobjects[i], initialized[i]));
            continue;
        }
        QualifiedType declared = entity_table[subobjects[i]].type;
        const struct Type &record = type_table[declared.unqualified()];
        if (record.kind == Type::Kind::LvalueReference ||
            record.kind == Type::Kind::RvalueReference ||
            (declared.cv().has(cv_const) &&
             (record.kind == Type::Kind::Fundamental ||
              record.kind == Type::Kind::Pointer ||
              record.kind == Type::Kind::Enumeration)))
            /* [dcl.init]/12, /7: a reference default-initialized, or an
               object of const-qualified type that is no class */
            return ill_formed(current_declaration,
                              "a reference member or a const member of "
                              "non-class type is not initialized by the "
                              "constructor",
                              "class.base.init");
        /* [class.base.init]/9.2: an anonymous union's variant members a
           user-provided constructor does not name are not initialized: the
           union's deleted default constructor is not called (libc++'s
           __tree_node, union { __node_value_type __value_; }) */
        EntityIndex own = function_state.function;
        bool user_provided =
            own && !entity_table[own].implicit && !declared_defaulted(own);
        if (record.kind == Type::Kind::ClassType &&
            entity_table[record.entity].kind == Entity::Kind::ClassType &&
            !(user_provided &&
              entity_table[record.entity].details().anonymous_object ==
                  subobjects[i]) &&
            default_constructor_deleted(record.entity)) {
            /* its default constructor is deleted ([class.default.ctor]/2),
               the deleted function called ([dcl.fct.def.delete]/2); C++03
               has none: [impl.clang] the subobject's class is ill-formed
               instead */
            if (cxx03_default_used(record.entity))
                continue;
            return ill_formed(current_declaration,
                              "a subobject's default constructor, which is "
                              "deleted, is called by the constructor",
                              "dcl.fct.def.delete");
        }
        VTRY(ra,
             default_array_initialization(at, subobjects[i], initialized[i]));
        if (initialized[i])
            continue;
        if (record.kind == Type::Kind::ClassType &&
            entity_table[record.entity].details().anonymous_object ==
                subobjects[i] &&
            has_constructors(record.entity)) {
            /* [class.union.anon]/1: an anonymous union's members belong to
               the class: its default member initializers run here.
               Before C++20 a constexpr constructor must initialize one
               member of each such union ([dcl.constexpr]/4): another
               anonymous union left alone is not analysed */
            /* (a constructor that is not constexpr, as libc++'s
               _LIBCPP_CONSTEXPR_SINCE_CXX26 ones before C++26, is not
               bound by it) */
            /* (a defaulted one, analysed with no function: as before) */
            bool constexpr_constructor =
                !function_state.function ||
                entity_table[function_state.function].constexpr_ ||
                (current_class() &&
                 entity_table[current_class()].defaulted_default_constructor);
            if (constexpr_constructor &&
                !tokens.files.behavior.has(
                    LanguageFeature::ThreeWayComparisonOperator))
                for (auto subobject : subobjects) {
                    const struct Type &other =
                        type_table[entity_table[subobject].type.unqualified()];
                    if (other.kind == Type::Kind::ClassType &&
                        entity_table[other.entity].details().anonymous_object ==
                            subobject &&
                        !variant_initialized(subobject))
                        return not_supported_because(
                            current_declaration, "dcl.constexpr",
                            "a constexpr constructor that leaves an anonymous "
                            "union uninitialized before C++20");
                }
            VTRY(r, anonymous_member_initializers(at, record.entity, designated,
                                                  initialized[i]));
            continue;
        }
        /* [class.default.ctor]/3: default-initialized through a trivial
           X() = default, it is left as it is */
        if (record.kind != Type::Kind::ClassType ||
            !has_constructors(record.entity) ||
            trivial_defaulted_default_constructor(record.entity))
            continue;
        ExpressionMeaning object;
        VTRY(r, subobject(at, subobjects[i], object));
        OwnedArray<ExpressionMeaning> none;
        InitializedValue value;
        constructing_base = entity_table[subobjects[i]].base_subobject;
        r = construct(current_declaration, entity_table[subobjects[i]].type,
                      none, object.node, value);
        constructing_base = false;
        if (r != AnalysisResult::WellFormed)
            return r;
        initialized[i] = statement_node(SemanticNode::Kind::ExpressionStatement,
                                        at, value.node);
        if (entity_table[subobjects[i]].virtual_base)
            initialized[i] = complete_object(initialized[i]);
    }
    /* [class.cdtor]/4: from the members' initialization on, a virtual
       call finds this class's final overriders: its virtual table pointer
       stored after the bases ([abi:vtable-ctor]) */
    OwnedArray<SemanticIndex> statements;
    for (uint32_t i = 0; i < initialized.size(); i++) {
        if (i == base_count)
            if (SemanticIndex store = vtable_pointer_store(c, at))
                statements.append(store);
        if (initialized[i])
            statements.append(initialized[i]);
    }
    if (initialized.size() == base_count)
        if (SemanticIndex store = vtable_pointer_store(c, at))
            statements.append(store);
    built = block_statement(at, statements);
    return AnalysisResult::WellFormed;
}

/* [ext:clang_source_location] where the default constructor f of a class
   with S() = default; is defined from: that declaration.  Any other
   function (a constructor template instantiated meanwhile): otherwise */
TokenIndex SemanticAnalysis::default_constructor_location(EntityIndex f,
                                                          TokenIndex otherwise)
{
    const Entity &x = entity_table[f];
    if (x.special != Entity::SpecialMember::Constructor ||
        type_table[x.type.unqualified()].parameter_count)
        return otherwise;
    TokenIndex written =
        entity_table[x.enclosing].details().defaulted_default_ctor_at;
    if (written)
        return written;
    return otherwise;
}

/* the subobject e (a base or a non-static data member) of *this, an lvalue
   ([expr.prim.this], [expr.unary.op]/1, [expr.ref]/6.2) */
AnalysisResult SemanticAnalysis::subobject(TokenIndex at, EntityIndex e,
                                           ExpressionMeaning &m)
{
    if (!entity_table[e].base_subobject) {
        AnalysisResult r = implicit_member_access(at, e, m);
        Type::Kind k = type_table[entity_table[e].type.unqualified()].kind;
        if (r == AnalysisResult::WellFormed &&
            (k == Type::Kind::LvalueReference ||
             k == Type::Kind::RvalueReference)) {
            /* a reference member is initialized itself ([dcl.init.ref]),
               not the object it would refer to ([expr.ref]/6.1) */
            m.type = entity_table[e].type;
            m.node = semantics.with(
                m.node, [&](SemanticNode &changed) { changed.type = m.type; });
        }
        return r;
    }
    VTRY(r, this_object(at, m));
    return base_subobject_of(at, e, m);
}

void SemanticAnalysis::construction_order(EntityIndex c,
                                          OwnedArray<EntityIndex> &order) const
{
    const Entity &x = entity_table[c];
    /* [class.base.init]/13.1: "First, and only for the constructor of the
       most derived class, virtual base classes are initialized" */
    for (uint32_t i = 0; i < x.details().virtual_base_count; i++)
        order.append(class_virtual_bases[x.details().first_virtual_base + i]);
    for (EntityIndex base_index : bases_of(x))
        if (!entity_table[base_index].virtual_base)
            order.append(base_index);
    for (EntityIndex member_index : members_of(x))
        if (!entity_table[member_index].base_subobject)
            order.append(member_index);
}

SemanticIndex SemanticAnalysis::subobject_store(const ExpressionMeaning &object,
                                                QualifiedType type,
                                                TokenIndex at,
                                                SemanticIndex value,
                                                bool initializes)
{
    /* [dcl.attr.nouniqueaddr]: an empty subobject may share its address with
       another member; do not write its padding byte */
    const struct Type &r = type_table[type.unqualified()];
    if (r.kind == Type::Kind::ClassType &&
        entity_table[r.entity].member_count == 0 &&
        entity_table[r.entity].details().base_count == 0 &&
        !entity_table[r.entity].details().dynamic)
        return statement_node(SemanticNode::Kind::ExpressionStatement, at,
                              value);
    ExpressionMeaning stored = object;
    stored.type = QualifiedType::make(type.unqualified(), cv_none);
    stored.evaluation = Constness::NotConstant;
    stored.entity = {};
    /* d: a member's store of its initialization (the constant evaluator's
       places under initialization) */
    /* (c: Assignment's bits, initializes 1 and member_store 2) */
    NodeOperands store = {.c = 2};
    /* a zero (a(), [dcl.init]/11) is stored only to initialize */
    if (initializes || semantics[value].kind == SemanticNode::Kind::Zero)
        store.c.bits |= 1;
    SemanticIndex assigned = expression_node(
        SemanticNode::Kind::Assignment, stored, at, object.node, value,
        static_cast<uint8_t>(PreprocessingOpOrPunc::Equal), &store);
    return statement_node(SemanticNode::Kind::ExpressionStatement, at,
                          assigned);
}

/* statement, run by the complete object constructor or destructor only
   ([abi:mangling-special-ctor-dtor] C1, D1): a virtual base's
   ([class.base.init]/13.1, [class.dtor]/13) */
SemanticIndex SemanticAnalysis::complete_object(SemanticIndex statement)
{
    return semantics.with(statement, [](SemanticNode &changed) {
        changed.edit<SemanticNode::Kind::ExpressionStatement>().set_variant(
            complete_object_only);
    });
}

SemanticIndex
SemanticAnalysis::block_statement(TokenIndex at,
                                  const OwnedArray<SemanticIndex> &statements)
{
    SemanticIndex built = statement_node(SemanticNode::Kind::Block, at);
    if (!statements.empty()) {
        semantics.set_list(built, {&statements[0], statements.size()});
    }
    return built;
}

ExpressionMeaning
SemanticAnalysis::array_element_at_index(TokenIndex at, SemanticIndex array,
                                         QualifiedType element,
                                         ValueCategory category)
{
    /* [expr.sub]/2: E1[E2] is *((E1)+(E2)), E1 the array converted to a
       pointer ([conv.array]) */
    ExpressionMeaning pointer;
    pointer.type = QualifiedType::make(type_table.pointer_to(element), cv_none);
    pointer.category = ValueCategory::Prvalue;
    pointer.evaluation = Constness::NotConstant;
    pointer.node = expression_node(SemanticNode::Kind::Conversion, pointer, at,
                                   array, 0, ConversionKind::ArrayToPointer);
    ExpressionMeaning index;
    index.type = QualifiedType::make(
        type_table.fundamental(FundamentalType::LongInt), cv_none);
    index.category = ValueCategory::Prvalue;
    index.evaluation = Constness::Unknown;
    index.node = expression_node(SemanticNode::Kind::ArrayIndex, index, at);
    ExpressionMeaning result;
    result.type = element;
    result.category = category;
    result.evaluation = Constness::NotConstant;
    result.node = expression_node(SemanticNode::Kind::Subscript, result, at,
                                  pointer.node, index.node);
    return result;
}

bool SemanticAnalysis::flattened_array(QualifiedType type, uint64_t &count,
                                       QualifiedType &element) const
{
    count = 1;
    element = type;
    while (type_table[element.unqualified()].kind == Type::Kind::Array) {
        const struct Type &r = type_table[element.unqualified()];
        if (!r.bound_known || !r.bound)
            return false;
        count *= r.bound;
        element = r.operand;
    }
    return element != type;
}

SemanticIndex SemanticAnalysis::array_loop_statement(TokenIndex at,
                                                     uint64_t count,
                                                     bool reverse,
                                                     SemanticIndex body)
{
    const NodeOperands counted = {.value = count};
    return statement_node(SemanticNode::Kind::ArrayLoop, at, body, reverse, 0,
                          0, &counted);
}

/* the classes of the subobjects of class c (its bases' and its members',
   arrays' elements), in the order of their construction */
/* (with_empty_arrays false leaves out a member array with no element,
   T a[0] ([ext:gnu_zero_length_array]): nothing of it is constructed or
   destroyed, so a constructor or destructor invokes none of its
   functions; whether a special member is deleted still counts it, as
   clang does [impl.clang]) */
void SemanticAnalysis::subobject_classes(EntityIndex c,
                                         OwnedArray<EntityIndex> &out,
                                         bool with_empty_arrays) const
{
    const Entity &x = entity_table[c];
    for (uint32_t i = 0; i < x.details().virtual_base_count; i++)
        out.append(
            type_table[entity_table[class_virtual_bases
                                        [x.details().first_virtual_base + i]]
                           .type.unqualified()]
                .entity);
    for (EntityIndex base : bases_of(x))
        if (!entity_table[base].virtual_base)
            out.append(
                type_table[entity_table[base].type.unqualified()].entity);
    for (EntityIndex member : members_of(x)) {
        const Entity &m = entity_table[member];
        if (m.base_subobject)
            continue;
        QualifiedType t = m.type;
        bool empty = false;
        while (type_table[t.unqualified()].kind == Type::Kind::Array) {
            const struct Type &dim = type_table[t.unqualified()];
            if (dim.bound_known && dim.bound == 0)
                empty = true;
            t = dim.operand;
        }
        if (empty && !with_empty_arrays)
            continue;
        if (type_table[t.unqualified()].kind == Type::Kind::ClassType)
            out.append(type_table[t.unqualified()].entity);
    }
}

/* [class.dtor]/9: "A defaulted destructor is a constexpr destructor if it
   satisfies the requirements for a constexpr destructor"; [dcl.constexpr]/5
   (n4861 /3): no virtual base class, and each subobject's destructor
   constexpr (none: trivial) */
bool SemanticAnalysis::implicit_destructor_constexpr(EntityIndex c,
                                                     unsigned depth)
{
    EntityIndex destructor = entity_table[c].details().destructor;
    if (!destructor || entity_table[destructor].constexpr_)
        return true;
    if (!entity_table[destructor].implicit || depth > 64 ||
        entity_table[c].details().virtual_base_count)
        return false;
    OwnedArray<EntityIndex> subobjects;
    subobject_classes(c, subobjects);
    for (EntityIndex sub : subobjects)
        if (!implicit_destructor_constexpr(sub, depth + 1))
            return false;
    entity_table[destructor].constexpr_ = true;
    return true;
}

/* a protected destructor of a base class is accessible from class c's
   members, one of a member's class is not ([class.access.base]/1) */
bool SemanticAnalysis::subobject_destructor_inaccessible(EntityIndex c,
                                                         EntityIndex k) const
{
    EntityIndex kd = entity_table[k].details().destructor;
    if (!kd)
        return false;
    Access access = entity_table[kd].access;
    if (access != Access::Protected) {
        if (access == Access::Public)
            return false;
        /* [class.access.base]/1: a private member is accessible in the
           members and friends of its class ([class.friend]/2), and of a
           class nested in it ([class.access.nest]/1) */
        for (EntityIndex e = c; !is_namespace(e); e = entity_table[e].enclosing)
            if (e == k || grants(k, e))
                return false;
        return true;
    }
    const Entity &x = entity_table[c];
    for (EntityIndex member_index : members_of(x)) {
        const Entity &m = entity_table[member_index];
        if (!m.base_subobject && element_class(m.type) == k)
            return true;
    }
    return false;
}

/*
 * [class.default.ctor]/1: "If there is no user-declared constructor for
 * class X, a non-explicit constructor having no parameters is implicitly
 * declared as defaulted"; /3: "A default constructor is trivial if it is
 * not user-provided and if ... (3.3) no non-static data member of its
 * class has a default member initializer, and (3.4) all the direct base
 * classes of its class have trivial default constructors, and (3.5) for
 * all the non-static data members of its class that are of class type
 * (or array thereof), each such class has a trivial default constructor";
 * [class.copy.ctor]/6: "If the class definition does not explicitly
 * declare a copy constructor, a non-explicit one is declared implicitly";
 * /11: it is trivial when each base's and member's is; [class.dtor]/4:
 * "If a class has no user-declared prospective destructor, a prospective
 * destructor is implicitly declared as defaulted"; /8: trivial when
 * each base's and member's is.  The non-trivial ones are declared here,
 * as entities like user-declared ones (inline, [class.default.ctor]/4:
 * "implicitly defined"); implicit_definitions gives them their bodies.
 * A trivial one is no entity: a copy copies the bytes, a default
 * construction or destruction does nothing.  Arrays of classes whose
 * construction or destruction runs code are not analysed.
 */
/*
 * [class.copy.ctor]/10.1: a subobject is moved by the constructor that
 * overload resolution selects for an xvalue of its class, which may be a
 * constructor template's specialization ([temp.over]/1; it is no move
 * constructor, [class.copy.ctor]/2).  One taking an rvalue reference to the
 * class binds the xvalue better than a deleted X(const X&)
 * ([over.ics.rank]/3.2.3).
 */
AnalysisResult SemanticAnalysis::moved_by_template(SyntaxRef n, EntityIndex k,
                                                   bool &moves)
{
    ExpressionMeaning from;
    from.category = ValueCategory::Xvalue;
    from.type = entity_table[k].type;
    from.evaluation = Constness::NotConstant;
    OwnedArray<OverloadCandidate> found;
    VTRY(probe,
         constructor_template_candidates(n, k, {&from, 1}, false, found));
    for (const OverloadCandidate &candidate : found) {
        const struct Type &parameter =
            type_table[type_table
                           .parameters(entity_table[candidate.function]
                                           .type.unqualified())[0]
                           .unqualified()];
        if (!entity_table[candidate.function].deleted &&
            parameter.kind == Type::Kind::RvalueReference &&
            parameter.operand.unqualified() ==
                entity_table[k].type.unqualified())
            moves = true;
    }
    return AnalysisResult::WellFormed;
}

/*
 * [class.union] before C++11 (C++03's 9.5/1): "An object of a class with a
 * non-trivial constructor, a non-trivial copy constructor, a non-trivial
 * destructor, or a non-trivial copy assignment operator cannot be a member
 * of a union"; [impl.clang] nor of an anonymous struct.  c: the union or
 * the anonymous struct.
 */
AnalysisResult SemanticAnalysis::cxx03_union_members(EntityIndex c, SyntaxRef n)
{
    if (tokens.files.behavior.has(LanguageFeature::RvalueReferences))
        return AnalysisResult::WellFormed;
    for (EntityIndex member_index : members_of(entity_table[c])) {
        const Entity &m = entity_table[member_index];
        if (m.kind != Entity::Kind::Variable || !m.nonstatic_member)
            continue;
        EntityIndex k = element_class(m.type);
        if (!is_class_entity(k))
            continue;
        bool known = true;
        bool trivial_default = trivial_default_constructor(k, known);
        if (!known)
            return not_supported_because(
                n, "class.union",
                "a union member whose default constructor's triviality is "
                "not known, before C++11");
        if (!trivial_default || !trivial_copy_constructor(k) ||
            !assigned_bitwise(k) || destroys(k))
            return ill_formed(n,
                              "a member of a union shall have no non-trivial "
                              "constructor, copy constructor, destructor or "
                              "copy assignment operator (before C++11)",
                              "class.union");
    }
    return AnalysisResult::WellFormed;
}

AnalysisResult SemanticAnalysis::implicit_special_members(EntityIndex c,
                                                          SyntaxRef n)
{
    /* (a copy: a probe below may make entities, which moves the table) */
    const Entity x = entity_table[c];
    /* [class.union] before C++11: the members of a union */
    if (x.union_) {
        VTRY(union_members, cxx03_union_members(c, n));
    }
    for (EntityIndex member_index : members_of(x)) {
        const Entity &m = entity_table[member_index];
        QualifiedType t = m.type;
        const struct Type &ar = type_table[t.unqualified()];
        if (ar.kind != Type::Kind::Array)
            continue;
        bool all_dims_known = true, flexible = false;
        while (type_table[t.unqualified()].kind == Type::Kind::Array) {
            const struct Type &dim = type_table[t.unqualified()];
            if (!dim.bound_known || dim.bound == 0)
                all_dims_known = false;
            if (!dim.bound_known)
                flexible = true;
            t = dim.operand;
        }
        if (all_dims_known)
            continue;
        /* a flexible array member, [ext:gnu_zero_length_array]: the
           elements of a
           flexible or zero-length array are neither constructed nor
           destroyed (clang's error for a class whose destruction runs
           code) */
        const struct Type &r = type_table[t.unqualified()];
        /* (a zero-length array has no element to destroy: clang accepts
           it, [impl.clang]) */
        if (r.kind == Type::Kind::ClassType && destroys(r.entity) && flexible)
            return ill_formed(n,
                              "a flexible array member of a type with "
                              "non-trivial destruction",
                              "ext:gnu_zero_length_array");
    }
    OwnedArray<EntityIndex> classes;
    subobject_classes(c, classes);
    /* (C++03's implicit default and copy constructors construct no
       element of a zero-length array: their definitions call nothing of
       a class met only there) */
    OwnedArray<EntityIndex> constructed;
    subobject_classes(c, constructed, false);
    /* [class.copy.assign]/12 before C++11: the implicit copy assignment
       operator is defined where it is used and calls each subobject's;
       one it cannot call is an error then, reported at the class
       (cxx03_assignment_used).  One never used is no error */
    if (!tokens.files.behavior.has(LanguageFeature::RvalueReferences))
        for (EntityIndex k : classes) {
            bool non_throwing = true, nonconst_form = false;
            if (!assigned_bitwise(k) &&
                subobject_assignment(k, c, false, non_throwing,
                                     nonconst_form) == AssignmentUse::Deleted) {
                cxx03_ill_formed_assignments.append(
                    {.entity = c, .specifier = n});
                break;
            }
        }
    bool construction = false, destruction = false, copy = false;
    /* [class.default.ctor]/3: not trivial when "no non-static data member
       of its class has a default member initializer" fails */
    for (EntityIndex member_index : members_of(x))
        if (entity_table[member_index].details().default_initializer)
            construction = true;
    /* /3.1, [class.copy.ctor]/11.1: a class with virtual functions has
       neither a trivial default constructor nor a trivial copy one; each
       stores the virtual table pointer ([class.cdtor]) */
    if (x.details().dynamic) {
        construction = true;
        copy = true;
    }
    for (EntityIndex k : classes) {
        /* /3.4, /3.5: a subobject's trivial X() = default keeps it trivial */
        if (has_constructors(k) && !trivial_defaulted_default_constructor(k))
            construction = true;
        if (destroys(k))
            destruction = true;
        if (!copy_copies_bytes(k))
            copy = true;
    }
    /* [class.default.ctor]/2, [class.copy.ctor]/10, [class.dtor]/7: an
       implicitly-declared one that would call a subobject's constructor
       or destructor that does not exist or is not accessible is defined
       as deleted, an error only where it is used: not analysed */
    bool declares_copy = false, copy_deleted = false;
    /* [ext.clang] before C++11 a move constructor (&& an extension) is no
       copy constructor: the implicit one is declared beside it, and the
       move members delete no copy member */
    bool cxx03 = !tokens.files.behavior.has(LanguageFeature::RvalueReferences);
    for (EntityIndex q : constructors_of(x))
        if (copy_or_move_constructor(c, q) &&
            !(cxx03 && first_parameter_rvalue_reference(q)))
            declares_copy = true;
    /* [class.copy.ctor]/8: "If the definition of a class X does not
       explicitly declare a move constructor, a non-explicit one will be
       implicitly declared as defaulted if and only if X does not have a
       user-declared copy constructor, copy assignment operator, move
       assignment operator, or destructor": otherwise a copy copies each
       subobject by its copy constructor */
    /* (a destructor declared implicitly, as a virtual one's override, is
       not user-declared) */
    bool user_destructor = x.details().destructor &&
                           !entity_table[x.details().destructor].implicit;
    /* [impl.clang] -fms-compatibility before MSVC 2015 (and no version
       given: not told apart here) does not let a written move assignment
       operator delete the copy constructor or stop the move constructor;
       the Windows target is MSVC 2015 or later, as cl is */
    bool written_move_assignment =
        (!tokens.files.behavior.microsoft_compatibility ||
         tokens.files.behavior.microsoft_abi) &&
        !cxx03 && declares_move_assignment(c, false);
    bool move_implicitly_declared =
        !declares_copy && !user_destructor &&
        !x.details().user_copy_assignments && !x.defaulted_copy_assignment &&
        !x.defaulted_move_assignment && !written_move_assignment;
    /* [class.copy.ctor]/8: the implicit move constructor X(X&&), declared
       when some subobject has a move constructor (otherwise a move copies
       as the copy does); defined as deleted, and then ignored by overload
       resolution ([over.match.funcs]/8), when a subobject can be neither
       moved nor copied */
    bool move_declared = false, move_deleted = false;
    /* a subobject that only a trivial X(X&&) = default moves, and one
       whose move does more than copy its bytes */
    bool moved_by_bytes = false, not_by_bytes = false;
    for (EntityIndex k : classes) {
        const Entity sub = entity_table[k];
        /* (C++03: a class met only as a zero-length array's element) */
        bool constructed_k = false;
        for (EntityIndex e : constructed)
            if (e == k)
                constructed_k = true;
        if (cxx03 && !constructed_k)
            continue;
        /* X() = default beside other constructors may be no entity
           (trivial_defaulted_default_constructor) */
        /* ([class.default.ctor]/1: a constructor template is a
           user-declared constructor: no implicit default one beside it,
           even where the implicit copy constructor, deleted, is no entity) */
        bool default_ok = (!sub.details().first_constructor ||
                           trivial_defaulted_default_constructor(k)) &&
                          !sub.details().constructor_templates &&
                          !sub.details().constructor_template &&
                          !sub.implicit_default_deleted,
             copy_ok = copy_copies_bytes(k), copy_usable = false,
             move_usable = false, move_seen = false;
        for (EntityIndex q : constructors_of(sub)) {
            /* [class.default.ctor]/1: "A default constructor for a class X
               is a constructor of class X for which each parameter that is
               not a function parameter pack has a default argument" */
            bool is_default = type_table[entity_table[q].type.unqualified()]
                                  .parameter_count ==
                              entity_table[q].details().default_arguments;
            /* [class.friend]/2: an implicit member of c is in c's context,
               so a friend of k may call it; an aggregate initialization
               of c is checked where it is ([dcl.init.aggr]/4) */
            bool allowed =
                entity_table[q].access == Access::Public || grants(k, c);
            /* [class.protected]/1, [class.access.base]: a protected one is the
               derived class's to call for its base subobject */
            if ((is_default || copy_or_move_constructor(k, q)) &&
                entity_table[q].access == Access::Protected) {
                bool ambiguous = false;
                bool has_member = false;
                for (EntityIndex member_index : members_of(x)) {
                    const Entity &member = entity_table[member_index];
                    if (member.nonstatic_member && !member.base_subobject &&
                        !member.details().default_initializer &&
                        element_class(member.type) == k)
                        has_member = true;
                }
                if (!has_member && base_step(c, k, ambiguous) && !ambiguous)
                    allowed = true;
            }
            /* [over.match.viable]/3: a constructor whose constraints are
               not satisfied is not viable, so it is no subobject's default,
               copy or move constructor (libc++'s atomic()) */
            if (entity_table[q].constraint_unsatisfied)
                continue;
            bool usable = allowed && !entity_table[q].deleted;
            bool is_move = false;
            if (copy_or_move_constructor(k, q))
                is_move =
                    type_table[type_table
                                   .parameters(
                                       entity_table[q].type.unqualified())[0]
                                   .unqualified()]
                        .kind == Type::Kind::RvalueReference;
            if (is_move) {
                move_seen = true;
                if (usable)
                    move_usable = true;
            }
            if (!usable)
                continue;
            if (is_default)
                default_ok = true;
            /* [class.copy.ctor]/10.1: a move constructor does not copy */
            if (copy_or_move_constructor(k, q) && !is_move) {
                /* [class.copy.ctor]/7: where the subobject's class has a
                   copy constructor of const X&, the implicit one is
                   X(const X&) and copies from a const source: X(X&) does
                   not bind to it */
                bool nonconst_form =
                    type_table[type_table
                                   .parameters(
                                       entity_table[q].type.unqualified())[0]
                                   .unqualified()]
                        .operand.cv() == cv_none;
                if (!nonconst_form || !has_const_copy_constructor(k))
                    copy_usable = true;
            }
        }
        /* X(const X&) = default, trivial, is no entity; nor is the
           implicit one beside a non-trivial move ([class.copy.ctor]/11) */
        if (sub.defaulted_copy_constructor || copy_ok)
            copy_usable = true;
        if (copy_usable)
            copy_ok = true;
        /* [class.copy.ctor]/10.1: a union-like class X's copy constructor is
           deleted when X "has a variant member with a non-trivial copy
           constructor", usable or not (libc++'s variant: its __union of an
           __alt<std::string>) */
        /* (the copy constructor's own triviality: X(const X&) = default
           beside a user-provided X(X&&) is trivial, copy_copies_bytes) */
        if (x.union_ && !copy_copies_bytes(k))
            copy_ok = false;
        /* [class.default.ctor]/2.1: a constructor template whose template
           arguments all have defaults and that takes no parameter (libc++'s
           unique_ptr()) is the subobject's default constructor */
        if (!default_ok && sub.details().constructor_templates && !sub.union_) {
            OwnedArray<OverloadCandidate> found;
            VTRY(probe,
                 constructor_template_candidates(n, k, {}, false, found));
            if (!found.empty())
                default_ok = true;
        }
        /* the subobject's move, by overload resolution on an xvalue: its
           move constructor if it declares one, else its copy constructor */
        /* [over.ics.ref]/3: a const member (unique_ptr const) does not bind
           to X(X&&)'s parameter, an xvalue of const T selects the copy
           constructor */
        bool const_member = false;
        for (EntityIndex member_index : members_of(x)) {
            const Entity &mj = entity_table[member_index];
            if (mj.base_subobject || element_class(mj.type) != k)
                continue;
            QualifiedType t = mj.type;
            while (type_table[t.unqualified()].kind == Type::Kind::Array)
                t = type_table[t.unqualified()].operand;
            if (t.cv().has(cv_const))
                const_member = true;
        }
        /* [class.copy.ctor]/11: a trivial X(X&&) = default may be no
           entity: it moves where a deleted X(const X&) cannot copy */
        bool trivial_move_only = !move_seen && sub.defaulted_move_constructor;
        if (move_seen && !copies_bytes(k))
            move_declared = true;
        /* ([class.copy.ctor]/11: the subobject's trivial X(X&&) = default
           moves by its bytes whether or not its copy constructor, which a
           user-provided one makes non-trivial, is usable) */
        if (trivial_move_only && !const_member &&
            (!copy_ok || !copies_bytes(k)))
            moved_by_bytes = true;
        else if (!copies_bytes(k))
            not_by_bytes = true;
        bool moves =
            ((move_seen && move_usable) || trivial_move_only) && !const_member;
        bool copies = copy_usable;
        if (!const_member && move_seen)
            copies = false;
        if (!copies_bytes(k) && !moves && !copies) {
            bool by_template = false;
            if (!move_seen && !const_member && !sub.union_ &&
                sub.details().constructor_templates) {
                VTRY(probe, moved_by_template(n, k, by_template));
            }
            /* [class.copy.ctor]/8, /10: the implicit move constructor is
               declared and calls what overload resolution selects */
            if (by_template)
                move_declared = true;
            else
                move_deleted = true;
        }
        /* [class.default.ctor]/2.2: a variant member of a union with a
           default member initializer does not delete the constructor */
        bool variant_initialized = false;
        if (x.union_)
            for (EntityIndex member_index : members_of(x))
                if (entity_table[member_index].details().default_initializer)
                    variant_initialized = true;
        /* (the constructor then initializes that member alone,
           [class.base.init]/9) */
        if (construction && !default_ok && !variant_initialized &&
            ((!x.details().first_constructor &&
              !x.details().constructor_templates &&
              !x.details().constructor_template) ||
             x.defaulted_default_constructor) &&
            default_constructed(c, k)) {
            /* C++03 has no deleted functions: the implicit default
               constructor's definition is ill-formed, reported at the
               class */
            /* [class.default.ctor]/2: the implicit default constructor is
               deleted, an error only where it is used */
            entity_table[c].implicit_default_deleted = true;
            if (!tokens.files.behavior.has(LanguageFeature::RvalueReferences))
                cxx03_ill_formed_defaults.append(
                    {.entity = c, .specifier = n, .by_subobject = true});
        }
        /* [class.copy.ctor]/10.1: the implicit copy constructor is
           deleted when a subobject's copy constructor is deleted or not
           accessible: none is declared, and a copy of the class, which
           does not copy its bytes, is refused where it is used */
        if (!copy_ok && (!declares_copy || x.defaulted_copy_constructor)) {
            /* C++03 has no deleted functions: [impl.clang] clang reports the
               implicit copy constructor's definition at the class */
            if (!tokens.files.behavior.has(LanguageFeature::RvalueReferences))
                cxx03_ill_formed_copies.append({.entity = c, .specifier = n});
            copy_deleted = true;
            entity_table[c].defaulted_copy_constructor = false;
        }
        /* [class.copy.ctor]/10.2, [class.default.ctor]/2.7: an
           implicit constructor beside a subobject's inaccessible
           destructor is deleted */
        if (subobject_destructor_inaccessible(c, k) &&
            (!x.details().destructor || !declares_copy ||
             !x.details().first_constructor)) {
            if (construction && !x.details().first_constructor)
                entity_table[c].implicit_default_deleted = true;
            copy_deleted = true;
            move_deleted = true;
        }
    }
    /* [temp.mem]/1: a constructor template is user-declared, and the
       implicit copy constructor is declared beside it
       ([class.copy.ctor]/6) */
    bool templates =
        x.details().constructor_template || x.details().constructor_templates;
    bool user_constructors = x.details().first_constructor != 0 || templates;
    if (templates) {
        construction = true;
        copy = true;
    }
    /* [dcl.fct.def.default]: X() = default beside other constructors: the
       default constructor, trivial or not, that a default-initialization
       chooses */
    bool has_default = false;
    for (EntityIndex k : constructors_of(x))
        if (!type_table[entity_table[k].type.unqualified()].parameter_count)
            has_default = true;
    if (x.defaulted_default_constructor && user_constructors && construction &&
        !has_default)
        declare_implicit(c, ImplicitMember::DefaultConstructor);
    /* [dcl.fct.def.default]/2: X(X&) = default is trivial when each
       subobject copies its bytes (no entity, construct); else it is declared
       as the implicit one of its form */
    if (entity_table[c].defaulted_nonconst_copy_constructor) {
        bool by_bytes = !entity_table[c].details().dynamic;
        for (EntityIndex k : classes)
            if (!copies_bytes(k))
                by_bytes = false;
        if (!by_bytes) {
            entity_table[c].defaulted_nonconst_copy_constructor = false;
            declare_implicit(c, ImplicitMember::CopyConstructor, true);
        }
    }
    bool user_copy = false;
    /* entity_table[c], not x: declare_implicit may have moved it */
    for (EntityIndex k : constructors_of(c))
        if (copy_or_move_constructor(c, k) &&
            !(entity_table[k].constraint_unsatisfied &&
              entity_table[k].superseded)) {
            /* (a constructor whose constraint is unsatisfied still is a
               user-declared one, [class.copy.ctor]/6: only the one a
               defaulted constructor replaced is left out)
               X(const X&) = default beside a user-declared X(X&): the
               defaulted one is an overload candidate too
               ([over.match.ctor]), declared as the implicit one */
            const struct Type &p = type_table
                [type_table.parameters(entity_table[k].type.unqualified())[0]
                     .unqualified()];
            if (entity_table[c].defaulted_copy_constructor &&
                p.kind == Type::Kind::LvalueReference &&
                !p.operand.cv().has(cv_const)) {
                copy = true;
                continue;
            }
            /* [class.copy.ctor]/6, /8: a user-provided X(X&&) beside
               X(const X&) = default: the defaulted copy constructor is
               the explicit declaration of the copy one, declared as the
               implicit one is */
            /* [class.copy.ctor]/11: its triviality is its own, not the
               move constructor's: trivial (no entity, construct copies the
               bytes) when the class is not dynamic and each subobject's
               copy is trivial, which copy says before this loop */
            if (p.kind == Type::Kind::RvalueReference &&
                entity_table[c].defaulted_copy_constructor &&
                !entity_table[c].defaulted_move_constructor)
                continue;
            /* ([ext.clang] before C++11 a move constructor is beside the
               implicit copy one) */
            if (p.kind == Type::Kind::RvalueReference && cxx03)
                continue;
            user_copy = true;
        }
    /* [class.copy.ctor]/11: X(X&&) = default is trivial when each
       subobject's move is (the analysed case: each copies its bytes);
       /6: it makes the implicit copy constructor deleted */
    const Entity &y = entity_table[c];
    bool written_move =
        y.defaulted_move_constructor || declares_move_constructor(c);
    /* [class.default.ctor]/1: X(const X&) = default (or X(X&)) is a
       user-declared constructor too, with no entity when trivial: no default
       constructor is declared beside it */
    /* ([namespace.udecl]/16: the constructors a using-declaration brings in
       include the base's default constructor, which the class then has) */
    if ((x.defaulted_copy_constructor ||
         x.defaulted_nonconst_copy_constructor) &&
        !x.defaulted_default_constructor && !user_constructors &&
        !x.inherits_constructors)
        entity_table[c].implicit_default_deleted = true;
    if (y.defaulted_move_constructor || y.defaulted_move_assignment) {
        bool trivial_move = !y.details().dynamic;
        /* ([class.copy.ctor]/11: a subobject whose copy is deleted still
           moves by its bytes when its own move is the trivial defaulted
           one) */
        for (EntityIndex k : classes)
            if (!copies_bytes(k) && !entity_table[k].defaulted_move_constructor)
                trivial_move = false;
        /* [class.default.ctor]/1: "If there is no user-declared
           constructor for class X, a non-explicit constructor having no
           parameters is implicitly declared as defaulted": X(X&&) =
           default is a user-declared constructor (with no entity when
           trivial), so none is.  No default constructor is, for every use
           analysis makes of it, a deleted one ([class.default.ctor]/2: "M
           has no default constructor or ... a function that is deleted");
           only the diagnostic differs (libc++'s <variant> __dtor) */
        if (y.defaulted_move_constructor && !y.defaulted_default_constructor &&
            !user_constructors && !y.inherits_constructors)
            entity_table[c].implicit_default_deleted = true;
        if (!user_copy && !y.defaulted_copy_constructor)
            copy_deleted = true;
        if (y.defaulted_move_constructor && !trivial_move) {
            entity_table[c].defaulted_move_constructor = false;
            /* [class.copy.ctor]/10.1: a union with a variant member that has
               a non-trivial move constructor has its defaulted move
               constructor defined as deleted */
            if (y.union_)
                move_deleted = true;
            /* [class.copy.ctor]/10: "A defaulted move constructor that
               is defined as deleted is ignored by overload resolution"
               ([over.match.funcs]/8) when a subobject can be neither
               moved nor copied: none is declared */
            size_t moves_before = 0;
            for (EntityIndex k : constructors_of(c))
                if (copy_or_move_constructor(c, k) &&
                    !entity_table[k].superseded)
                    moves_before++;
            if (!move_deleted)
                declare_implicit(c, ImplicitMember::MoveConstructor);
            move_declared = false;
            /* [over.match.funcs]/8: a constrained defaulted move
               constructor that is ignored leaves the earlier one it
               superseded a candidate again */
            size_t moves_after = 0;
            for (EntityIndex k : constructors_of(c))
                if (copy_or_move_constructor(c, k) &&
                    !entity_table[k].superseded)
                    moves_after++;
            if (moves_after == moves_before)
                for (EntityIndex k : constructors_of(c))
                    if (entity_table[k].superseded &&
                        type_table[type_table
                                       .parameters(entity_table[k]
                                                       .type.unqualified())[0]
                                       .unqualified()]
                                .kind == Type::Kind::RvalueReference) {
                        entity_table[k].superseded = false;
                        entity_table[k].constraint_unsatisfied = false;
                    }
        }
    }
    /* [class.copy.ctor]/10.1: a union with a variant member that has a
       non-trivial copy/move constructor has its implicit copy/move
       constructor defined as deleted; a union that declares its own
       copy or move constructor (LLVM's APFloat::Storage) has neither
       implicit one ([class.copy.ctor]/6, /8) */
    if (entity_table[c].union_ &&
        (!declares_copy || x.defaulted_copy_constructor ||
         x.defaulted_move_constructor)) {
        for (EntityIndex k : classes) {
            /* the copy constructor's own triviality ([class.copy.ctor]/11),
               not the other special members': a variant member with a
               default member initializer (V8's Float32 in
               ConstantOp::Storage) has a non-trivial default constructor
               and a trivial copy */
            if (!copy_copies_bytes(k))
                copy_deleted = true;
            /* (the move: analysis has no triviality of its own for it; a
               defaulted move constructor defined as deleted is ignored by
               overload resolution, [over.match.funcs]/8, so the copy
               serves) */
            /* (a defaulted move constructor of the member that is kept is
               trivial, [class.copy.ctor]/11: next to a deleted copy it
               still moves the union's bytes) */
            if (!trivial_special_members(k) &&
                !entity_table[k].defaulted_move_constructor)
                move_deleted = true;
        }
    }
    /* [class.copy.ctor]/10.4: a non-static data member of rvalue
       reference type makes the defaulted copy constructor deleted */
    for (EntityIndex member_index : members_of(c)) {
        const Entity &m = entity_table[member_index];
        if (m.kind == Entity::Kind::Variable && m.nonstatic_member &&
            type_table[m.type.unqualified()].kind ==
                Type::Kind::RvalueReference)
            copy_deleted = true;
    }
    /* [class.copy.ctor]/10.2: "a potentially constructed subobject type
       M ... that cannot be copied/moved because overload resolution ...
       results in ... a function that is deleted": a subobject whose
       implicit copy constructor is deleted, or whose only copy constructor
       is a deleted X(const X&) (clang's OMPDeclarativeDirective<Decl>,
       whose forwarding constructor template loses to it) */
    for (EntityIndex k : classes) {
        bool deleted_copy = entity_table[k].implicit_copy_deleted;
        bool live_copy = false;
        for (EntityIndex f = entity_table[k].details().first_constructor; f;
             f = entity_table[f].details().next_constructor) {
            if (!copy_or_move_constructor(k, f))
                continue;
            const struct Type &p = type_table
                [type_table.parameters(entity_table[f].type.unqualified())[0]
                     .unqualified()];
            if (p.kind != Type::Kind::LvalueReference)
                continue;
            if (entity_table[f].deleted)
                deleted_copy = true;
            else
                live_copy = true;
        }
        if (deleted_copy && !live_copy && !user_copy && !declares_copy &&
            !entity_table[c].defaulted_copy_constructor)
            copy_deleted = true;
    }
    /* [class.copy.ctor]/7: "If the class definition declares a move
       constructor or move assignment operator, the implicitly declared copy
       constructor is defined as deleted": a written move assignment too */
    if (!declares_copy && !x.defaulted_copy_constructor &&
        written_move_assignment)
        copy_deleted = true;
    entity_table[c].implicit_copy_deleted = copy_deleted;
    if (copy && !user_copy && !copy_deleted) {
        bool nonconst_copy = false;
        for (EntityIndex k : classes)
            if (!has_const_copy_constructor(k))
                nonconst_copy = true;
        /* [dcl.fct.def.default]/2: X(const X&) = default where the
           implicit one would be X(X&): ill-formed before C++20, deleted
           from C++20 (not analysed) */
        if (nonconst_copy && entity_table[c].defaulted_copy_constructor &&
            tokens.files.behavior.edition < StandardEdition::Cplusplus20)
            return ill_formed(n,
                              "an explicitly defaulted X(const X&) whose "
                              "implicit declaration would take a non-const "
                              "reference is ill-formed",
                              "dcl.fct.def.default");
        if (nonconst_copy && entity_table[c].defaulted_copy_constructor)
            return not_supported_because(
                n, "dcl.fct.def.default",
                "X(const X&) = default where a subobject's copy "
                "constructor takes a non-const reference");
        declare_implicit(c, ImplicitMember::CopyConstructor, nonconst_copy);
    }
    /* [class.copy.ctor]/8: beside a constructor template the implicit
       X(X&&) is a constructor of its own even where each subobject moves
       by its copy: a template whose specialization takes X&& would
       otherwise beat the copy X(const X&) for an xvalue ([over.ics.rank]/
       3.2.3), where X(X&&) wins as a non-template ([over.match.best]/2.4;
       LLVM's MachOBuilderLoadCommandImplBase, a variadic forwarding
       constructor beside a base with a virtual destructor).  A class that
       copies its bytes has it as trivial_implicit_move_declared's
       candidate */
    if (move_implicitly_declared && !move_declared && !move_deleted &&
        !written_move && !entity_table[c].union_ &&
        (not_by_bytes || entity_table[c].details().dynamic) &&
        (x.details().constructor_templates || x.details().constructor_template))
        move_declared = true;
    entity_table[c].implicit_move_deleted =
        move_implicitly_declared && move_declared && move_deleted;
    /* C++03 has no move constructors ([class.copy.ctor]/3 is C++11's) */
    if (move_implicitly_declared && move_declared && !move_deleted &&
        tokens.files.behavior.has(LanguageFeature::RvalueReferences)) {
        /* a union's variant members are not moved by analysis */
        if (entity_table[c].union_)
            return not_supported_because(
                n, "class.copy.ctor",
                "an implicit move constructor of a union");
        declare_implicit(c, ImplicitMember::MoveConstructor);
    }
    if (!user_constructors && !entity_table[c].implicit_default_deleted &&
        (construction || entity_table[c].details().first_constructor)) {
        /* [class.default.ctor]/2: "A defaulted default constructor for
           class X is defined as deleted if ... any non-variant non-static
           data member with no default member initializer is of reference
           type" (or a const one without a brace-or-equal-initializer): a
           deleted function has no definition ([dcl.fct.def.delete]), and an
           aggregate with such members is initialized by a braced list,
           which calls no constructor ([dcl.init.aggr]) */
        if (default_constructor_deleted(c))
            entity_table[c].implicit_default_deleted = true;
        else
            declare_implicit(c, ImplicitMember::DefaultConstructor);
    }
    if (entity_table[c].defaulted_default_constructor &&
        default_constructor_deleted(c)) {
        entity_table[c].implicit_default_deleted = true;
        for (EntityIndex k : constructors_of(c))
            if (entity_table[k].implicit &&
                !type_table[entity_table[k].type.unqualified()].parameter_count)
                entity_table[k].deleted = true;
    }
    /* C++03 has no deleted functions: the implicit default constructor's
       definition is ill-formed where it is used ([class.ctor]/7 there) */
    if (!tokens.files.behavior.has(LanguageFeature::RvalueReferences) &&
        !user_constructors &&
        (entity_table[c].implicit_default_deleted ||
         default_constructor_deleted(c)) &&
        !cxx03_ill_formed_default(c))
        cxx03_ill_formed_defaults.append({.entity = c, .specifier = n});
    if (destruction && !entity_table[c].details().destructor)
        declare_implicit(c, ImplicitMember::Destructor);
    VTRY(assignments, implicit_assignments(c));
    /* [class.copy.ctor]/8, /11: without a move constructor of its own the
       class would copy a subobject that can only be moved: its implicit
       one, trivial as that subobject's (no entity, as X(X&&) = default;
       after the assignments, which a user-declared one would delete) */
    if (move_implicitly_declared && !written_move && moved_by_bytes &&
        !move_declared && !move_deleted &&
        tokens.files.behavior.has(LanguageFeature::RvalueReferences)) {
        /* ([class.copy.ctor]/10: a union's implicit move constructor is
           deleted for a variant member with a non-trivial move; with only
           trivial ones it is trivial: libstdc++'s variant of a
           move-only alternative) */
        if (!not_by_bytes && !entity_table[c].details().dynamic) {
            entity_table[c].defaulted_move_constructor = true;
            entity_table[c].implicit_move_constructor = true;
        } else if (!entity_table[c].union_)
            declare_implicit(c, ImplicitMember::MoveConstructor);
    }
    VTRY(accessible, defaulted_assignment_access(c, n));
    return inherit_constructors(c, n);
}

/*
 * [namespace.udecl]/3: "If a using-declarator names a constructor, its
 * nested-name-specifier shall name a direct base class of the class being
 * defined", and /1 "it declares that the class inherits the set of
 * constructor declarations introduced by the using-declarator".  Kept until
 * the class is complete (inherit_constructors).  A base that is no direct
 * one has no rules.  [class.inhctor.init]/1: the inheriting constructor
 * initializes c's virtual bases itself, as a defaulted default constructor
 * does, and invokes the inherited one as for a mem-initializer of the base,
 * which for a base with virtual bases of its own is its base-object
 * constructor; a virtual base named by the using-declaration is initialized
 * by the inherited constructor itself.
 */
AnalysisResult SemanticAnalysis::inheriting_using(UsingDeclarator n,
                                                  TokenIndex at,
                                                  EntityIndex base)
{
    EntityIndex c = defining_class;
    EntityIndex b = {};
    for (EntityIndex k : bases_of(c)) {
        if (entity_table[k].type.unqualified() ==
            entity_table[base].type.unqualified())
            b = k;
    }
    if (!b)
        return ill_formed(n,
                          "a using-declarator naming a constructor shall "
                          "name a direct base class",
                          "namespace.udecl");
    for (const InheritingDeclaration &d : inheriting)
        if (d.c == c && d.base == b)
            /* [namespace.udecl]/9: again */
            return AnalysisResult::WellFormed;
    InheritingDeclaration d;
    d.c = c;
    d.base = b;
    d.at = at;
    inheriting.append(d);
    entity_table[c].inherits_constructors = true;
    return AnalysisResult::WellFormed;
}

/*
 * [namespace.udecl]/16: "Constructors that are introduced by a
 * using-declaration are treated as though they were constructors of the
 * derived class when looking up the constructors of the derived class ...
 * or forming a set of overload candidates", /15: "If a constructor ...
 * brought from a base class into a derived class has the signature of a
 * constructor of the derived class, it is hidden by it", and
 * [over.match.funcs]/8 excludes the base's copy and move constructors from
 * the one-argument case (they are not inherited here at all), the default
 * constructor has the derived class's own.  One constructor of class c per
 * constructor of the base: of its parameters, forwarding to it
 * ([class.inhctor.init]/1); declared at the class's end, after the
 * implicit special members (which an inherited constructor does not
 * suppress, [class.default.ctor]/1).  Default arguments, ellipsis,
 * constructor templates have no rules.
 */
AnalysisResult SemanticAnalysis::inherit_constructors(EntityIndex c,
                                                      SyntaxRef n)
{
    /* by index: declaring a constructor may append to inheriting */
    size_t scanned = 0;
    while (scanned < inheriting.size()) {
        size_t current = scanned++;
        if (inheriting[current].c != c)
            continue;
        EntityIndex base_class =
            type_table[entity_table[inheriting[current].base]
                           .type.unqualified()]
                .entity;
        if (entity_table[base_class].details().constructor_template)
            return not_supported_because(n, "temp.mem",
                                         "inherited constructors from a base "
                                         "with a constructor template");
        /* [class.default.ctor]/1: c has an implicit default constructor
           unless a constructor is user-declared, which hides the base's
           X(); else the base's is c's too (clang: "a default constructor
           is inherited") */
        /* ([class.copy.ctor]/1: an explicitly defaulted copy or move
           constructor is user-declared too) */
        bool user_declared = entity_table[c].defaulted_default_constructor ||
                             entity_table[c].defaulted_copy_constructor ||
                             entity_table[c].defaulted_move_constructor ||
                             entity_table[c].details().constructor_template ||
                             entity_table[c].details().constructor_templates;
        for (EntityIndex k : constructors_of(c))
            if (!entity_table[k].implicit)
                user_declared = true;
        if (entity_table[base_class].details().constructor_templates) {
            EntityIndex from =
                entity_table[base_class].details().constructor_templates;
            EntityIndex to = entity_table[c].details().constructor_templates;
            if (!to) {
                to = make_held_name(entity_table[c].name, c);
                entity_table.set(entity_table[c],
                                 &EntityDetails::constructor_templates, to);
            }
            for (size_t i = 0, m = function_templates.size(); i < m; i++)
                if (function_templates.at_index(i).name == from &&
                    !function_templates.at_index(i).unusable) {
                    FunctionTemplate copy = function_templates.at_index(i);
                    copy.name = to;
                    function_templates.append(copy);
                }
        }
        /* [class.default.ctor]/1: the inherited constructors are no
           user-declared ones, so c has its implicit default constructor;
           a trivial one is no entity until a constructor beside it makes
           the default-initialization ask for one */
        bool has_default = false;
        for (EntityIndex k : constructors_of(c))
            if (entity_table[k].implicit &&
                !type_table[entity_table[k].type.unqualified()].parameter_count)
                has_default = true;
        /* ([class.default.ctor]/2: deleted when the base has no default
           constructor, or a deleted one) */
        if (!user_declared && !has_default &&
            !entity_table[c].implicit_default_deleted &&
            (default_constructor_deleted(base_class) ||
             inheriting_constructor_deleted(c, {})))
            entity_table[c].implicit_default_deleted = true;
        if (!user_declared && !has_default &&
            !entity_table[c].implicit_default_deleted)
            declare_implicit(c, ImplicitMember::DefaultConstructor);
        bool base_default = false;
        for (EntityIndex k : constructors_of(base_class))
            if (!type_table[entity_table[k].type.unqualified()].parameter_count)
                base_default = true;
        if (user_declared && !base_default &&
            (!entity_table[base_class].details().first_constructor ||
             trivial_defaulted_default_constructor(base_class)) &&
            !default_constructor_deleted(base_class))
            inherit_trivial_default_constructor(c);
        for (EntityIndex k : constructors_of(base_class)) {
            const struct Type base_type =
                type_table[entity_table[k].type.unqualified()];
            if (copy_or_move_constructor(base_class, k) ||
                (!base_type.parameter_count && !user_declared))
                continue;
            OwnedArray<QualifiedType> parameters;
            for (uint32_t i = 0; i < base_type.parameter_count; i++) {
                parameters.append(type_table.parameters(
                    entity_table[k].type.unqualified())[i]);
            }
            /* hidden by a constructor of c with the signature */
            bool hidden = false;
            for (EntityIndex q : constructors_of(c)) {
                const struct Type &own =
                    type_table[entity_table[q].type.unqualified()];
                if (own.parameter_count != base_type.parameter_count ||
                    own.variadic != base_type.variadic)
                    continue;
                bool same = true;
                for (uint32_t i = 0; i < own.parameter_count; i++)
                    if (type_table
                            .parameters(entity_table[q].type.unqualified())[i]
                            .unqualified() != parameters[i].unqualified())
                        same = false;
                /* [namespace.udecl]/15: hidden by one of c's own; one
                   inherited from another base stays beside it, and a call
                   that chooses between them is ambiguous
                   ([over.match.best]/3) */
                if (same && !entity_table[q].details().inherited_constructor)
                    hidden = true;
            }
            if (hidden)
                continue;
            QualifiedType v = QualifiedType::make(
                type_table.fundamental(FundamentalType::Void), cv_none);
            QualifiedType type = QualifiedType::make(
                type_table.function(
                    v, {parameters.data(), base_type.parameter_count},
                    base_type.variadic, base_type.non_throwing),
                cv_none);
            EntityIndex e = entity_table.make(Entity::Kind::Function,
                                              entity_table[c].name, c);
            Entity &f = entity_table[e];
            f.type = type;
            f.nonstatic_member = true;
            f.special = Entity::SpecialMember::Constructor;
            f.inline_ = true;
            f.defined = true;
            f.implicit = true;
            entity_table.set(f, &EntityDetails::inherited_constructor, k);
            f.linkage_of_name = entity_table[c].linkage_of_name;
            f.explicit_ = entity_table[k].explicit_;
            f.deleted =
                entity_table[k].deleted ||
                inheriting_constructor_deleted(c, inheriting[current].base);
            f.access = entity_table[k].access;
            /* [dcl.fct.default]/1: a call that needs a default argument
               that was not analysed is refused, as of the base's */
            f.unknown_defaults = entity_table[k].unknown_defaults;
            entity_table.set(f, &EntityDetails::first_default,
                             entity_table[k].details().first_default);
            entity_table.set(f, &EntityDetails::default_arguments,
                             entity_table[k].details().default_arguments);
            /* (a nested class's base may be a member class whose
               defaults wait for the enclosing class's end) */
            if (!is_namespace(entity_table[c].enclosing)) {
                InheritedDefaults later;
                later.inherited = e;
                later.base = k;
                inherited_defaults.append(later);
            }
            EntityIndex last = entity_table[c].details().first_constructor;
            if (!last) {
                entity_table.set(entity_table[c],
                                 &EntityDetails::first_constructor, e);
                continue;
            }
            while (entity_table[last].details().next_constructor)
                last = entity_table[last].details().next_constructor;
            entity_table.set(entity_table[last],
                             &EntityDetails::next_constructor, e);
        }
    }
    return AnalysisResult::WellFormed;
}

/*
 * [namespace.udecl]/14: a base's default constructor is inherited as any
 * other, so it is a candidate of c beside c's user-declared constructors.  A
 * trivial one is no entity to forward to, and invoking it does what c's
 * defaulted default constructor does ([class.inhctor.init]/1: the other
 * subobjects "as if by a defaulted default constructor"): that is declared,
 * unless c has a constructor without parameters of its own, which hides the
 * base's ([namespace.udecl]/15), or would have it deleted.
 */
void SemanticAnalysis::inherit_trivial_default_constructor(EntityIndex c)
{
    if (entity_table[c].defaulted_default_constructor)
        return;
    for (EntityIndex k : constructors_of(c))
        if (!type_table[entity_table[k].type.unqualified()].parameter_count)
            return;
    if (!default_constructor_deleted(c))
        declare_implicit(c, ImplicitMember::DefaultConstructor);
}

/*
 * [namespace.udecl]/14, [class.inhctor.init]/1: chosen, a specialization of a
 * constructor template of a base of c that c inherits, becomes c's inheriting
 * constructor for it: one that initializes the base subobject with it and
 * the rest of c as a defaulted default constructor does, in every class
 * between them
 */
AnalysisResult SemanticAnalysis::inherit_specialization(SyntaxRef at,
                                                        EntityIndex c,
                                                        EntityIndex &chosen)
{
    EntityIndex owner = entity_table[chosen].enclosing;
    /* the direct base that has it: its own, or one that inherits it */
    EntityIndex through = {};
    for (const InheritingDeclaration &d : inheriting) {
        if (d.c != c)
            continue;
        EntityIndex b =
            type_table[entity_table[d.base].type.unqualified()].entity;
        if (b == owner) {
            through = b;
            break;
        }
        if (entity_table[b].details().constructor_templates)
            through = b;
    }
    if (!through)
        return AnalysisResult::WellFormed;
    EntityIndex inner = chosen;
    if (through != owner) {
        VTRY(r, inherit_specialization(at, through, inner));
        if (inner == chosen)
            return AnalysisResult::WellFormed;
    }
    for (const InheritedSpecialization &s : inherited_specializations)
        if (s.c == c && s.inner == inner) {
            chosen = s.constructor;
            return AnalysisResult::WellFormed;
        }
    EntityIndex e =
        entity_table.make(Entity::Kind::Function, entity_table[c].name, c);
    const Entity from = entity_table[inner];
    Entity &f = entity_table[e];
    f.type = from.type;
    f.nonstatic_member = true;
    f.special = Entity::SpecialMember::Constructor;
    f.inline_ = true;
    f.defined = true;
    f.implicit = true;
    f.constexpr_ = from.constexpr_;
    entity_table.set(f, &EntityDetails::inherited_constructor, inner);
    /* ([abi:mangling]: its name has the specialization's arguments) */
    f.instantiation = from.instantiation;
    f.linkage_of_name = entity_table[c].linkage_of_name;
    f.explicit_ = from.explicit_;
    f.deleted = from.deleted;
    f.access = from.access;
    entity_table.set(f, &EntityDetails::first_default,
                     from.details().first_default);
    entity_table.set(f, &EntityDetails::default_arguments,
                     from.details().default_arguments);
    inherited_specializations.append(
        {.c = c, .inner = inner, .constructor = e});
    chosen = e;
    if (from.deleted)
        return AnalysisResult::WellFormed;
    /* a definition in the class's context, within the construction's */
    InstantiationContext context;
    enter_instantiation(context, entity_table[c].enclosing, at);
    ScopedValue<EntityIndex> member_context(access_class, c);
    AnalysisResult r = define_defaulted_special_member(c, e, at);
    leave_instantiation(context);
    return r;
}

/*
 * [class.inhctor.init]/1: the base subobject `base` of a constructor
 * inherited from it, "initialized by the invocation of the inherited
 * constructor" with the inheriting constructor's parameters: an xvalue
 * for one of class type or of rvalue reference type, the parameter
 * itself otherwise (the arguments are forwarded as std::forward would).
 * [class.inhctor.init]/1: "as if by the invocation of the inherited
 * constructor" on the original arguments, so a class parameter passed by
 * address ([abi:calls]) is the base's parameter object itself: no copy or
 * move, and the original caller destroys it.
 */
AnalysisResult SemanticAnalysis::inherited_base_construct(
    TokenIndex at, const struct InheritedCall &call, EntityIndex base,
    SemanticIndex &statement)
{
    ExpressionMeaning object;
    VTRY(r, subobject(at, base, object));
    QualifiedType base_type = entity_table[base].type;
    EntityIndex chosen = call.constructor;
    QualifiedType function = entity_table[chosen].type;
    OwnedArray<SemanticIndex> nodes;
    for (uint32_t i = 0; i < call.parameters.size(); i++) {
        EntityIndex p = call.parameters[i];
        QualifiedType declared = entity_table[p].type;
        const struct Type kind = type_table[declared.unqualified()];
        ExpressionMeaning from;
        from.type = declared;
        from.category = ValueCategory::Lvalue;
        if (kind.kind == Type::Kind::LvalueReference) {
            from.type = kind.operand;
        } else if (kind.kind == Type::Kind::RvalueReference) {
            from.type = kind.operand;
            from.category = ValueCategory::Xvalue;
        } else if (kind.kind == Type::Kind::ClassType) {
            from.category = ValueCategory::Xvalue;
        }
        from.evaluation = Constness::NotConstant;
        from.node =
            expression_node(SemanticNode::Kind::Entity, from, at, p.index());
        if (kind.kind == Type::Kind::ClassType && !trivial_class(kind.entity)) {
            from.node = semantics.with(
                from.node, [&](SemanticNode &changed) { changed.op = 1; });
            nodes.append(from.node);
            continue;
        }
        InitializedValue one;
        VTRY_SET(
            r, initialize_with(current_declaration, from,
                               type_table.parameters(function.unqualified())[i],
                               InitForm::Copy)
                   .into(one));
        nodes.append(one.node);
    }
    ExpressionMeaning made;
    made.type = QualifiedType::make(base_type.unqualified(), cv_none);
    made.category = ValueCategory::Prvalue;
    made.evaluation = Constness::Unknown;
    SemanticIndex built = expression_node(SemanticNode::Kind::Construct, made,
                                          at, object.node, chosen.index());
    if (!nodes.empty())
        semantics.set_list(built, {&nodes[0], nodes.size()});
    statement =
        statement_node(SemanticNode::Kind::ExpressionStatement, at, built);
    return AnalysisResult::WellFormed;
}

/* an implicitly-declared constructor (the copy constructor X(const X&)
   when copy) or destructor of class c, public and inline */
/*
 * [class.copy.ctor]/7: whether class c has a copy constructor whose first
 * parameter is "of type const M& or const volatile M&": one declared with
 * such a parameter, X(const X&) = default, or none declared (the implicit
 * one then has the form X(const X&) or, when a subobject has none, X(X&),
 * which is then c's own, declared with its parameter).
 */
bool SemanticAnalysis::has_const_copy_constructor(EntityIndex c) const
{
    const Entity &x = entity_table[c];
    if (x.defaulted_copy_constructor)
        return true;
    bool any = x.defaulted_nonconst_copy_constructor;
    for (EntityIndex k : constructors_of(x)) {
        if (!copy_or_move_constructor(c, k))
            continue;
        const struct Type &p =
            type_table[type_table
                           .parameters(entity_table[k].type.unqualified())[0]
                           .unqualified()];
        if (p.kind != Type::Kind::LvalueReference)
            continue;
        any = true;
        if (p.operand.cv().has(cv_const))
            return true;
    }
    return !any;
}

void SemanticAnalysis::declare_implicit(EntityIndex c, ImplicitMember kind,
                                        bool nonconst)
{
    QualifiedType v = QualifiedType::make(
        type_table.fundamental(FundamentalType::Void), cv_none);
    QualifiedType parameter;
    size_t count = 0;
    if (kind == ImplicitMember::CopyConstructor) {
        /* [class.copy.ctor]/7: "The implicitly-declared copy constructor
           for a class X will have the form X::X(const X&) if each potentially
           constructed subobject of a class type M (or array thereof) has a
           copy constructor whose first parameter is of type const M& or
           const volatile M&"; otherwise X::X(X&) */
        Qualifiers parameter_cv = cv_const;
        if (nonconst)
            parameter_cv = cv_none;
        parameter = QualifiedType::make(
            type_table.lvalue_reference_to(QualifiedType::make(
                entity_table[c].type.unqualified(), parameter_cv)),
            cv_none);
        count = 1;
    }
    if (kind == ImplicitMember::MoveConstructor) {
        /* [class.copy.ctor]/3: "If the definition of a class X does not
           explicitly declare a move constructor, a non-explicit one will
           be implicitly declared as defaulted" with the form X::X(X&&) */
        parameter = QualifiedType::make(
            type_table.rvalue_reference_to(QualifiedType::make(
                entity_table[c].type.unqualified(), cv_none)),
            cv_none);
        count = 1;
    }
    /* [except.spec]/8: an implicitly-declared destructor is non-throwing
       when its subobjects' are (all of the classes analysed); part of the
       type since C++17 */
    bool destructor = kind == ImplicitMember::Destructor;
    bool non_throwing =
        destructor && tokens.files.behavior.has(
                          LanguageFeature::ExceptionSpecificationInType);
    QualifiedType type = QualifiedType::make(
        type_table.function(v, {&parameter, count}, false, non_throwing),
        cv_none);
    EntityIndex e =
        entity_table.make(Entity::Kind::Function, entity_table[c].name, c);
    Entity &f = entity_table[e];
    f.type = type;
    f.nonstatic_member = true;
    f.special = Entity::SpecialMember::Constructor;
    if (destructor)
        f.special = Entity::SpecialMember::Destructor;
    /* [except.spec]/8: an implicitly declared destructor's is non-throwing
       (its subobjects' are, of the classes analysed); /7's of the other
       special members is left unrecorded */
    if (destructor)
        f.exceptions.allows = ExceptionSpecification::Allowance::None;
    f.inline_ = true;
    f.defined = true;
    f.implicit = true;
    f.linkage_of_name = entity_table[c].linkage_of_name;
    /* explicit X() = default */
    f.explicit_ = kind == ImplicitMember::DefaultConstructor &&
                  entity_table[c].explicit_default_constructor;
    if (destructor) {
        entity_table.set(entity_table[c], &EntityDetails::destructor, e);
        return;
    }
    if (!entity_table[c].details().first_constructor) {
        entity_table.set(entity_table[c], &EntityDetails::first_constructor, e);
        return;
    }
    EntityIndex k = entity_table[c].details().first_constructor;
    while (entity_table[k].details().next_constructor)
        k = entity_table[k].details().next_constructor;
    entity_table.set(entity_table[k], &EntityDetails::next_constructor, e);
}

/*
 * [class.default.ctor]/4: "an implicitly-defined default constructor
 * performs the set of initializations of the class that would be performed
 * by a user-written default constructor for that class with no
 * ctor-initializer and an empty compound-statement"; [class.copy.ctor]/14:
 * "The implicitly-defined copy/move constructor for a non-union class X
 * performs a memberwise copy/move of its bases and members ... in the
 * order of their initialization", each "direct-initialized with the
 * corresponding base or member of x"; [class.dtor]/12: the implicitly
 * defined destructor is a user-written one "with an empty
 * function-body".  The bodies of class c's implicitly-declared special
 * members, at the end of its definition n.
 */
AnalysisResult SemanticAnalysis::define_defaulted_special_member(
    EntityIndex c, EntityIndex f, SyntaxRef n, bool after_declaration)
{
    current_declaration = n;
    /* [class.base.init]/13: an abstract class's constructor does not
       construct its virtual bases: not analysed */
    if (after_declaration && entity_table[c].details().virtual_base_count &&
        abstract_class(entity_table[c].type))
        after_declaration = false;
    if (after_declaration &&
        (entity_table[f].special == Entity::SpecialMember::Constructor ||
         entity_table[f].special == Entity::SpecialMember::Destructor) &&
        !entity_table[c].union_) {
        /* [dcl.fct.def.default]/3: defaulted after its first declaration, a
           function that would be implicitly deleted is ill-formed; a
           subobject's deleted or inaccessible destructor deletes a
           constructor ([class.default.ctor]/2, [class.copy.ctor]/10) and
           the destructor ([class.dtor]/7) */
        OwnedArray<EntityIndex> subobjects;
        subobject_classes(c, subobjects);
        for (EntityIndex sub : subobjects)
            if (entity_table[sub].kind == Entity::Kind::ClassType &&
                (destructor_deleted(sub) ||
                 subobject_destructor_inaccessible(c, sub)))
                return ill_formed(n,
                                  "defaulting this function would delete it "
                                  "after its first declaration",
                                  "dcl.fct.def.default");
    }
    TokenIndex at = default_constructor_location(f, n.first_token());
    struct DefiningScope {
        bool &flag;
        bool before;
        ~DefiningScope()
        {
            flag = before;
        }
    } defining = {.flag = defining_defaulted_member,
                  .before = defining_defaulted_member};
    defining_defaulted_member = true;
    /* defaulted on its first declaration: defined only when odr-used */
    struct DeferringScope {
        EntityIndex &by;
        EntityIndex before;
        ~DeferringScope()
        {
            by = before;
        }
    } deferring = {.by = needs_deferred_by, .before = needs_deferred_by};
    if (!after_declaration)
        needs_deferred_by = f;
    SynthesizedFunction sf;
    begin_synthesized(
        sf, f,
        QualifiedType::make(type_table.fundamental(FundamentalType::Void),
                            cv_none),
        QualifiedType::make(type_table.pointer_to(QualifiedType::make(
                                entity_table[c].type.unqualified(), cv_none)),
                            cv_none));
    const struct Type &ft = type_table[entity_table[f].type.unqualified()];
    EntityIndex source = {};
    OwnedArray<EntityIndex> forwarded;
    if (entity_table[f].details().inherited_constructor) {
        for (uint32_t i = 0; i < ft.parameter_count; i++)
            forwarded.append(synthesized_variable(
                sf,
                type_table.parameters(entity_table[f].type.unqualified())[i],
                true));
    } else if (ft.parameter_count)
        source = synthesized_variable(
            sf, type_table.parameters(entity_table[f].type.unqualified())[0],
            true);
    AnalysisResult r = AnalysisResult::WellFormed;
    member_initializer_failed = false;
    SemanticIndex members = {}, destructions = {};
    if (entity_table[f].special == Entity::SpecialMember::Destructor) {
        /* [class.cdtor]/4: the destructor's virtual table pointer */
        if (!destructor_vtable_store_unneeded(c))
            members = vtable_pointer_store(c, at);
        destructions = subobject_destructions(c, at);
    } else if (entity_table[f].details().inherited_constructor) {
        InheritedCall call{.constructor =
                               entity_table[f].details().inherited_constructor,
                           .parameters = forwarded};
        for (const InheritingDeclaration &d : inheriting)
            if (d.c == c &&
                type_table[entity_table[d.base].type.unqualified()].entity ==
                    entity_table
                        [entity_table[f].details().inherited_constructor]
                            .enclosing)
                call.base = d.base;
        r = ctor_initializer(SyntaxElement(), members, call);
    } else if (source) {
        bool move =
            type_table[type_table
                           .parameters(entity_table[f].type.unqualified())[0]
                           .unqualified()]
                .kind == Type::Kind::RvalueReference;
        r = implicit_copy(c, n, source, members, move);
    } else
        r = ctor_initializer(SyntaxElement(), members);
    finish_synthesized(sf, n, at, statement_node(SemanticNode::Kind::Block, at),
                       members, destructions);
    if (r == AnalysisResult::IllFormed && after_declaration)
        return ill_formed(n,
                          "defaulting this function would delete it after "
                          "its first declaration",
                          "dcl.fct.def.default");
    if (r == AnalysisResult::IllFormed) {
        /* [class.default.ctor]/2, [class.copy.ctor]/10: a defaulted
           special member that would be ill-formed is defined as
           deleted (an error only where it is used): not analysed */
        if (entity_table[f].special == Entity::SpecialMember::Destructor)
            return not_supported_because(n, "class.default.ctor",
                                         "a destructor that would be deleted");
        /* [namespace.udecl]/16 with [class.default.ctor]/2: an inheriting
           constructor whose initialization would be ill-formed is deleted,
           an error where it is used */
        if (entity_table[f].details().inherited_constructor) {
            entity_table[f].deleted = true;
            return AnalysisResult::WellFormed;
        }
        /* C++03 has no deleted functions: an implicit copy constructor
           whose definition is ill-formed is an error where it is used,
           reported at the class (cxx03_copy_used) */
        if (source && entity_table[f].implicit &&
            !tokens.files.behavior.has(LanguageFeature::RvalueReferences)) {
            cxx03_ill_formed_copies.append({.entity = c, .specifier = n});
            return AnalysisResult::WellFormed;
        }
        /* [class.copy.ctor]/10: defined as deleted; the definition is
           requested by a use ([dcl.fct.def.delete]/2: ill-formed) */
        if (source)
            return ill_formed(n,
                              "a defaulted copy or move that would be "
                              "deleted is used",
                              "dcl.fct.def.delete");
        /* [class.mem]/6: an ill-formed default member initializer is
           an error of the class (reported there), whether the constructor
           is deleted or not */
        if (member_initializer_failed)
            return r;
        return not_supported_because(n, "class.default.ctor",
                                     "a default constructor that would be "
                                     "deleted");
    }
    return r;
}

AnalysisResult SemanticAnalysis::implicit_definitions(EntityIndex c,
                                                      SyntaxRef n)
{
    OwnedArray<EntityIndex> implicit;
    for (EntityIndex k : constructors_of(c))
        if (entity_table[k].implicit && !entity_table[k].deleted)
            implicit.append(k);
    if (entity_table[c].details().destructor &&
        entity_table[entity_table[c].details().destructor].implicit)
        implicit.append(entity_table[c].details().destructor);
    for (EntityIndex f : implicit) {
        ScopedValue deferred(needs_deferred_by);
        if (!entity_table[f].member_definition_needed)
            needs_deferred_by = f;
        AnalysisResult r = define_defaulted_special_member(c, f, n);
        if (r != AnalysisResult::WellFormed)
            return r;
    }
    return implicit_assignment_definitions(c, n);
}

/* [class.copy.ctor]/14: each base and member of *this direct-initialized
   from the corresponding one of the source (the parameter, a const X&) */
AnalysisResult SemanticAnalysis::implicit_copy(EntityIndex c, SyntaxRef n,
                                               EntityIndex source,
                                               SemanticIndex &built, bool move)
{
    TokenIndex at = n.first_token();
    OwnedArray<EntityIndex> order;
    construction_order(c, order);
    /* [class.copy.ctor]/10: a defaulted copy constructor is deleted when a
       subobject's copy constructor is: found before any subobject is
       constructed, which would use the others' (variant<long, move_only>'s
       _Move_ctor_base before its _Enable_copy_move) */
    if (!move) {
        for (EntityIndex e : order) {
            QualifiedType sub = entity_table[e].type;
            if (type_table[sub.unqualified()].kind != Type::Kind::ClassType)
                continue;
            EntityIndex k = type_table[sub.unqualified()].entity;
            bool deleted_copy = false, other_copy = false;
            for (EntityIndex ctor : constructors_of(k)) {
                const struct Type &ct =
                    type_table[entity_table[ctor].type.unqualified()];
                if (ct.parameter_count != 1)
                    continue;
                QualifiedType p0 = type_table.parameters(
                    entity_table[ctor].type.unqualified())[0];
                if (type_table[p0.unqualified()].kind !=
                        Type::Kind::LvalueReference ||
                    type_table[type_table[p0.unqualified()]
                                   .operand.unqualified()]
                            .entity != k ||
                    !entity_table[ctor].deleted)
                    continue;
                deleted_copy = true;
            }
            (void)other_copy;
            if (deleted_copy)
                return AnalysisResult::IllFormed;
        }
    }
    OwnedArray<SemanticIndex> statements;
    /* (read once: a virtual base's construct may add a dynamic class and
       move the table) */
    bool abstract_class = false;
    if (Optional<const DynamicClass &> dynamic = dynamic_of(c))
        abstract_class = dynamic->abstract;
    for (EntityIndex e : order) {
        /* [special]/7 (cwg1658): "For an abstract class, the virtual base
           classes are not copied or moved": the abstract class is never a
           most derived class */
        if (entity_table[e].virtual_base && abstract_class)
            continue;
        ExpressionMeaning from;
        from.category = ValueCategory::Lvalue;
        from.type = type_table[entity_table[source].type.unqualified()].operand;
        from.evaluation = Constness::NotConstant;
        from.node = expression_node(SemanticNode::Kind::Entity, from, at,
                                    source.index());
        AnalysisResult r = AnalysisResult::WellFormed;
        if (entity_table[e].base_subobject)
            r = base_subobject_of(at, e, from);
        else
            r = member_access(at, e, from);
        if (r != AnalysisResult::WellFormed)
            return r;
        /* [class.copy.ctor]/14: the move constructor initializes each
           subobject from "static_cast<T&&>(x_i)", an xvalue */
        if (move)
            from.category = ValueCategory::Xvalue;
        ExpressionMeaning object;
        VTRY_SET(r, subobject(at, e, object));
        QualifiedType type = entity_table[e].type;
        const struct Type &record = type_table[type.unqualified()];
        uint64_t elements = 0;
        QualifiedType et;
        if (flattened_array(type, elements, et) &&
            type_table[et.unqualified()].kind == Type::Kind::ClassType &&
            !copies_bytes(type_table[et.unqualified()].entity)) {
            QualifiedType from_et =
                QualifiedType::make(et.unqualified(), et.cv() | from.type.cv());
            /* [class.copy.ctor]/14: "if the member is an array, each
               element is direct-initialized with the corresponding
               subobject of x" */
            ValueCategory source_category = ValueCategory::Lvalue;
            if (move)
                source_category = ValueCategory::Xvalue;
            ExpressionMeaning dst_elem = array_element_at_index(
                at, object.node, et, ValueCategory::Lvalue);
            OwnedArray<ExpressionMeaning> arguments;
            arguments.append(array_element_at_index(at, from.node, from_et,
                                                    source_category));
            InitializedValue value;
            r = construct(n, et, arguments, dst_elem.node, value);
            if (r == AnalysisResult::IllFormed)
                return not_supported_because(
                    n, "class.copy.ctor",
                    "an array element's copy is ill-formed");
            if (r != AnalysisResult::WellFormed)
                return r;
            /* (a trivial constructor selected: the element's bytes) */
            SemanticIndex element = value.node;
            if (element == arguments[0].node)
                element = subobject_store(dst_elem, et, at, element);
            else
                element = statement_node(
                    SemanticNode::Kind::ExpressionStatement, at, element);
            statements.append(
                array_loop_statement(at, elements, false, element));
            continue;
        }
        if (record.kind == Type::Kind::ClassType &&
            !copies_bytes(record.entity)) {
            OwnedArray<ExpressionMeaning> arguments;
            arguments.append(from);
            InitializedValue value;
            constructing_base = entity_table[e].base_subobject;
            r = construct(n, type, arguments, object.node, value);
            constructing_base = false;
            /* [class.copy.ctor]/10: "A defaulted copy/move constructor for
               a class X is defined as deleted if X has ... a potentially
               constructed subobject type M (or array thereof) that cannot
               be copied/moved because overload resolution
               ([over.match]), as applied to find M's corresponding
               constructor, results in an ambiguity or a function that is
               deleted or inaccessible"; /7 gives X(X&) when a subobject's
               copy constructor takes a non-const reference: neither is
               analysed */
            if (r == AnalysisResult::IllFormed)
                return ill_formed(n,
                                  "a subobject's copy is deleted, ambiguous or "
                                  "inaccessible (defined as deleted)",
                                  "class.copy.ctor");
            if (r != AnalysisResult::WellFormed)
                return r;
            /* a trivial constructor selected where the class's copy is
               not (X(X&&) = default beside a user's X(const X&)): construct
               gives the source, whose bytes are the subobject's */
            if (value.node == arguments[0].node)
                statements.append(
                    subobject_store(object, type, at, value.node));
            else
                statements.append(statement_node(
                    SemanticNode::Kind::ExpressionStatement, at, value.node));
            if (entity_table[e].virtual_base)
                statements.back() = complete_object(statements.back());
            continue;
        }
        if (record.kind == Type::Kind::LvalueReference ||
            record.kind == Type::Kind::RvalueReference) {
            /* [class.copy.ctor]/10.4: a copy constructor is deleted for a
               member of rvalue reference type; (/14) a reference member is
               direct-initialized from the source's, binding the same
               object ([dcl.init.ref]); for a move, "static_cast<T&&>(x_i)"
               with T an lvalue reference stays an lvalue ([dcl.ref]/6) */
            if (record.kind == Type::Kind::RvalueReference && !move)
                return not_supported_because(
                    n, "class.copy.ctor",
                    "a member of rvalue reference type (defined as deleted)");
            if (record.kind == Type::Kind::LvalueReference)
                from.category = ValueCategory::Lvalue;
            VTRY_VALUE(bound, initialize_with(n, from, type, InitForm::Direct));
            statements.append(subobject_store(object, type, at, bound.node));
            continue;
        }
        if (record.kind == Type::Kind::ClassType &&
            entity_table[e].field == UINT32_MAX &&
            (!entity_table[e].virtual_base || empty_class(record.entity)))
            /* an empty base: no bytes */
            continue;
        VTRY_SET(r, operand_value(n, from));
        statements.append(subobject_store(object, type, at, from.node));
        if (entity_table[e].virtual_base)
            statements.back() = complete_object(statements.back());
    }
    /* [class.cdtor]/4: the copy's virtual table pointer is its class's,
       not the source's */
    if (SemanticIndex store = vtable_pointer_store(c, at))
        statements.append(store);
    built = block_statement(at, statements);
    return AnalysisResult::WellFormed;
}

/*
 * [class.dtor]/13: "After executing the body of the destructor and
 * destroying any objects with automatic storage duration allocated within
 * the body, a destructor for class X calls the destructors for X's direct
 * non-variant non-static data members, the destructors for X's
 * non-virtual direct base classes ... Bases and members are destroyed in
 * the reverse order of the completion of their constructor": a block of
 * the calls, 0 if none.
 */
SemanticIndex SemanticAnalysis::subobject_destructions(EntityIndex c,
                                                       TokenIndex at)
{
    /* a union's members are all variant members: none is destroyed */
    if (entity_table[c].union_)
        return {};
    OwnedArray<EntityIndex> order;
    construction_order(c, order);
    OwnedArray<SemanticIndex> statements;
    for (size_t i = order.size(); i-- > 0;) {
        const struct Type r =
            type_table[entity_table[order[i]].type.unqualified()];
        /* an array of arrays' elements as one sequence ([dcl.array]/6) */
        QualifiedType et = r.operand;
        uint64_t bound = r.bound;
        while (r.kind == Type::Kind::Array &&
               type_table[et.unqualified()].kind == Type::Kind::Array) {
            const struct Type &inner = type_table[et.unqualified()];
            bound *= inner.bound;
            et = inner.operand;
        }
        if (r.kind == Type::Kind::Array && r.bound_known && bound > 0 &&
            type_table[et.unqualified()].kind == Type::Kind::ClassType &&
            entity_table[type_table[et.unqualified()].entity]
                .details()
                .destructor) {
            EntityIndex destructor =
                entity_table[type_table[et.unqualified()].entity]
                    .details()
                    .destructor;
            ExpressionMeaning arr;
            if (subobject(at, order[i], arr) != AnalysisResult::WellFormed)
                return {};
            /* [class.dtor]/13: "the elements of an array are destroyed in
               reverse order of their construction" */
            ExpressionMeaning elem =
                array_element_at_index(at, arr.node, et, ValueCategory::Lvalue);
            ExpressionMeaning call;
            call.type = QualifiedType::make(
                type_table.fundamental(FundamentalType::Void), cv_none);
            call.category = ValueCategory::Prvalue;
            call.evaluation = Constness::NotConstant;
            SemanticIndex destroyed =
                expression_node(SemanticNode::Kind::Destroy, call, at,
                                elem.node, destructor.index());
            statements.append(array_loop_statement(
                at, bound, true,
                statement_node(SemanticNode::Kind::ExpressionStatement, at,
                               destroyed)));
            continue;
        }
        if (r.kind != Type::Kind::ClassType ||
            !entity_table[r.entity].details().destructor)
            continue;
        /* (an anonymous union's members are variant members of c, which
           are not destroyed: no destructor of the unnamed union is
           called) */
        if (entity_table[r.entity].details().anonymous_object == order[i] &&
            entity_table[r.entity].union_)
            continue;
        /* read before subobject adds types, which may move r */
        EntityIndex destructor = entity_table[r.entity].details().destructor;
        ExpressionMeaning object;
        if (subobject(at, order[i], object) != AnalysisResult::WellFormed)
            return {};
        ExpressionMeaning call;
        call.type = QualifiedType::make(
            type_table.fundamental(FundamentalType::Void), cv_none);
        call.category = ValueCategory::Prvalue;
        call.evaluation = Constness::NotConstant;
        SemanticIndex destroyed =
            expression_node(SemanticNode::Kind::Destroy, call, at, object.node,
                            destructor.index());
        statements.append(statement_node(
            SemanticNode::Kind::ExpressionStatement, at, destroyed));
        if (entity_table[order[i]].virtual_base)
            statements.back() = complete_object(statements.back());
    }
    if (statements.empty())
        return {};
    return block_statement(at, statements);
}

/*
 * [dcl.fct.def.general]/1:
 *     function-body:
 *         ctor-initializer_opt compound-statement
 *         function-try-block
 * [class.base.init]/1: "the ctor-initializer ... shall appear only in the
 * definition of a constructor" (else ill-formed: clang's "only
 * constructors take base initializers").
 */
AnalysisResult
SemanticAnalysis::special_member_body(FunctionDefinition definition,
                                      FunctionBody body)
{
    SyntaxElement init = body.any_ctor_initializer();
    ScopedValue<EntityIndex> deferring(needs_deferred_by, needs_deferred_by);
    defer_needs_of_instantiated_body(last_declared);
    if (body.defaulted()) {
        /* [dcl.fct.def.default]/1: out-of-class = default for a constructor
           or destructor (e.g. X::X() = default; X::~X() = default;) */
        EntityIndex f = last_declared;
        EntityIndex c = entity_table[f].enclosing;
        /* [dcl.fct.def.default]/2: of the implicit declaration's type */
        if (type_table[entity_table[f].type.unqualified()].variadic)
            return ill_formed(definition,
                              "an explicitly-defaulted function cannot be "
                              "variadic",
                              "dcl.fct.def.default");
        if (entity_table[f].special == Entity::SpecialMember::Constructor ||
            entity_table[f].special == Entity::SpecialMember::Destructor)
            return define_defaulted_special_member(c, f, definition, true);
    }
    if (body.deleted() && entity_table[last_declared].first_declaration !=
                              entity_table[last_declared].last_declaration)
        return ill_formed(definition,
                          "a deleted definition of a function shall be the "
                          "first declaration of the function",
                          "dcl.fct.def.delete");
    if (!body.any_compound_statement())
        return not_supported_because(definition, "dcl.fct.def.general",
                                     "a constructor or destructor definition "
                                     "without a compound-statement body");
    if (init && entity_table[last_declared].special !=
                    Entity::SpecialMember::Constructor)
        return ill_formed(init,
                          "a ctor-initializer shall appear only in the "
                          "definition of a constructor",
                          "class.base.init");
    EntityIndex self = last_declared;
    const Entity &f = entity_table[last_declared];
    if (f.constexpr_ && f.special == Entity::SpecialMember::Destructor &&
        !tokens.files.behavior.has(
            LanguageFeature::ConstexprWithoutConstantResult)) {
        /* [dcl.constexpr]/5: a constexpr destructor requires constexpr
           destructors for its class subobjects. A trivial destructor
           has no entity. */
        OwnedArray<EntityIndex> subobjects;
        subobject_classes(f.enclosing, subobjects);
        for (EntityIndex sub : subobjects) {
            EntityIndex dtor = entity_table[sub].details().destructor;
            if (!dtor || entity_table[dtor].constexpr_)
                continue;
            /* (an implicit destructor is constexpr when its own subobjects'
               are: a class of an anonymous struct holding a member whose
               destructor is constexpr, libc++'s compressed pair) */
            if (entity_table[dtor].implicit &&
                implicit_destructor_constexpr(sub))
                continue;
            /* [dcl.constexpr]/6: a member of an instantiated class
               template that would not satisfy the requirements is not
               constexpr, and no error */
            if (instantiating || class_instantiating || instantiation_depth) {
                entity_table[last_declared].constexpr_ = false;
                break;
            }
            if (entity_table[dtor].implicit)
                return not_supported_because(
                    definition, "dcl.constexpr",
                    "a constexpr destructor of a class with a subobject whose "
                    "implicit destructor is not constexpr");
            return ill_formed(definition,
                              "a constexpr destructor requires constexpr "
                              "subobject destructors",
                              "dcl.constexpr");
        }
    }
    /* the body first: its ctor-initializer says whether the constructor
       delegates ([class.base.init]/6) */
    AnalysisResult result = analyse_function_body(
        definition, body.any_compound_statement(), init, body.try_handlers());
    /* (the body may have grown the entity table) */
    const Entity &g = entity_table[self];
    if (g.special == Entity::SpecialMember::Constructor && g.delegating) {
        /* [except.ctor]/4: "If the compound-statement of the function-body
           of a delegating constructor for an object exits via an
           exception, the object's destructor is invoked": the class's own
           destructor is potentially invoked, not its subobjects'
           ([class.base.init]/12) */
        EntityIndex owner = g.enclosing;
        if (destructor_deleted(owner))
            return worse(result,
                         ill_formed(definition,
                                    "the destructor of the class is "
                                    "potentially invoked by the delegating "
                                    "constructor and it is deleted",
                                    "except.ctor"));
        EntityIndex dtor = entity_table[owner].details().destructor;
        if (dtor && !instantiation_depth) {
            entity_table[dtor].member_needed_by = definition;
            mark_needed(dtor);
        }
    }
    if (g.special == Entity::SpecialMember::Constructor &&
        !entity_table[g.enclosing].union_ && !g.delegating) {
        /* [class.base.init]/12: "In a non-delegating constructor, the
           destructor for each potentially constructed subobject of class
           type is potentially invoked ([class.dtor])": one that is deleted
           makes the definition ill-formed ([dcl.fct.def.delete]/2) */
        OwnedArray<EntityIndex> subobjects;
        subobject_classes(g.enclosing, subobjects, false);
        for (EntityIndex sub : subobjects)
            if (entity_table[sub].kind == Entity::Kind::ClassType &&
                (destructor_deleted(sub) ||
                 subobject_destructor_inaccessible(g.enclosing, sub)))
                return worse(result,
                             ill_formed(definition,
                                        "the destructor of a potentially "
                                        "constructed subobject is potentially "
                                        "invoked by the constructor and it is "
                                        "deleted",
                                        "class.base.init"));
        /* the destructors it potentially invokes are used by this
           definition ([temp.inst]/4: an argument-dependent error in an
           instantiated one makes it ill-formed), those of an unnamed
           union's or struct's members too */
        OwnedArray<EntityIndex> pending;
        for (EntityIndex sub : subobjects)
            pending.append(sub);
        for (size_t i = 0; i < pending.size(); i++) {
            EntityIndex sub = pending[i];
            if (entity_table[sub].kind != Entity::Kind::ClassType)
                continue;
            if (entity_table[sub].details().anonymous_object)
                subobject_classes(sub, pending);
            EntityIndex dtor = entity_table[sub].details().destructor;
            if (!dtor || instantiation_depth)
                continue;
            entity_table[dtor].member_needed_by = definition;
            mark_needed(dtor);
        }
    }
    return result;
}

/*
 * [class.mfct]/2: "A member function definition that appears outside of
 * the class definition shall appear in a namespace scope enclosing the
 * class definition."  [dcl.meaning]/1: the qualified declarator-id refers
 * to a constructor or the destructor declared in the class.
 */
AnalysisResult SemanticAnalysis::special_member_definition(SyntaxRef n,
                                                           uint32_t at)
{
    /* a decl-specifier-seq before the declarator holds constexpr and inline
       alone (function_specifiers_only) */
    bool constexpr_specified = false, inline_specified = false;
    SyntaxElement preceding;
    if (at > 0)
        preceding = first_element(n.elements(at - 1));
    if (at > 0 && preceding.is(SyntaxKind::DeclSpecifierSeq))
        function_specifiers_only(preceding, constexpr_specified, none_value,
                                 none_value, inline_specified);
    auto body = n.function_definition().function_body();
    if (n.size() != at + 2 || !body || at_block_scope() ||
        function_state.active)
        return not_supported_because(
            n, "dcl.fct.def.general",
            "an out-of-class special member definition of an unhandled form, "
            "such as at block scope");
    QualifiedType type = QualifiedType::make(
        type_table.fundamental(FundamentalType::Void), cv_none);
    SyntaxRef conversion = conversion_function_id_of(n);
    if (conversion) {
        VTRY(cr, qualified_conversion_type(n, conversion, type));
    }
    VTRY(attributes, refuse_unapplied_leading_attributes(n));
    DeclaratorMeaning m;
    function_cv = cv_none;
    function_ref = RefQualifier::None;
    function_parameters.clear();
    /* [class.access]/6, as init_declarators */
    EntityIndex context = declarator_access_class(n);
    if (!context)
        context = access_class;
    ScopedValue<EntityIndex> member_context(access_class, context);
    AnalysisResult r = declarator(n, first_element(n.elements(at)), type, m);
    in_member_declarator = false;
    if (r != AnalysisResult::WellFormed)
        return r;
    /* [dcl.fct.default]/6: default arguments added to the class's
       declaration's (added_special_defaults, once the member is known) */
    bool added_defaults = false;
    for (const ParameterMeaning &p : function_parameters)
        if (p.default_argument)
            added_defaults = true;
    VTRY_SET(r, refuse_unapplied_attributes(n, m.gnu_flags, m.section));
    EntityIndex c = m.qualifier;
    if (!c || !m.has_id || m.aligned ||
        (m.gnu_flags & (GnuFlag::Packed | GnuFlag::Used)))
        return not_supported_because(
            n, "dcl.fct.def.general",
            "an out-of-class special member with no class qualifier or name, "
            "or with alignment, packed or used");
    if (conversion && instantiating) {
        Specified s;
        s.constexpr_ = constexpr_specified;
        s.inline_ = inline_specified;
        EntityIndex e = {};
        VTRY_SET(r, declare_specialization(n, m.id, type, s, m.exceptions, e));
        if (!body.plain())
            return not_supported_because(
                n, "dcl.fct.def.general",
                "a conversion function specialization whose body is not plain");
        last_declared = e;
        AnalysisResult br = analyse_function_body(n, body.compound_statement());
        last_declared = e;
        return br;
    }
    if (!conversion && instantiating && !m.destructor &&
        tokens.identifier(m.id) == entity_table[c].name) {
        /* [temp.expl.spec]/1: the definition of an explicit
           specialization of a constructor template, which declares the
           specialization (named_specialization made it) */
        Specified s;
        s.constexpr_ = constexpr_specified;
        s.inline_ = inline_specified;
        EntityIndex e = {};
        VTRY_SET(r, declare_specialization(n, m.id, type, s, m.exceptions, e));
        last_declared = e;
        AnalysisResult br = special_member_body(n, body);
        last_declared = e;
        return br;
    }
    EntityIndex e = {};
    if (conversion) {
        /* [class.conv.fct]: the conversion function of the declared type
           and cv-qualifiers (its cv-qualifier-seq is const here, unlike a
           constructor's or destructor's) */
        e = overload_of_type(own_conversion_functions(c), type, function_cv,
                             function_ref);
    } else if (tokens.identifier(m.id) != entity_table[c].name) {
        /* [class.ctor]/1, [class.dtor]/1: a constructor's declarator-id
           and the name after a destructor's ~ is the injected-class-name:
           a typedef-name of the class is ill-formed (cwg298's B::B() and
           C::~C()) */
        if (!entity_table[c].instantiation &&
            !tokens.files.behavior.microsoft_extensions)
            return ill_formed_at_token(m.id,
                                       "a constructor or destructor is "
                                       "declared with the injected-class-name, "
                                       "not a typedef-name of the class",
                                       "class.dtor");
        /* ~ with another name */
        return not_supported_because(
            n, "class.dtor",
            "a destructor name that differs from its class name");
    } else if (m.destructor) {
        e = entity_table[c].details().destructor;
    } else {
        /* [temp.inst]/15: a specialization's declaration whose
           noexcept-specifier is not instantiated yet (C++17 puts it in the
           type) is the one whose definition has the other */
        for (EntityIndex k : constructors_of(c)) {
            bool pending_spec =
                entity_table[k].exceptions.allows ==
                    ExceptionSpecification::Allowance::Unknown &&
                without_noexcept(entity_table[k].type) ==
                    without_noexcept(type);
            if (entity_table[k].type == type || pending_spec)
                e = k;
        }
    }
    if (!e || (function_qualified() && !conversion))
        return ill_formed_at_token(m.id,
                                   "when the declarator-id is qualified, the "
                                   "declaration shall refer to a previously "
                                   "declared member of the class",
                                   "dcl.meaning");
    VTRY_SET(r, constexpr_redeclaration(m.id, e, constexpr_specified));
    VTRY_SET(r, compatible_exceptions(
                    m.id, e, resolved_exceptions(m.exceptions, type, {})));
    /* [basic.def.odr]/1 */
    if (entity_table[e].defined)
        return ill_formed_at_token(m.id,
                                   "no translation unit shall contain more "
                                   "than one definition of any function",
                                   "basic.def.odr");
    if (added_defaults && !conversion && !m.destructor) {
        VTRY_SET(r, added_special_defaults(n, c, e));
    }
    entity_table[e].defined = true;
    if (inline_specified)
        entity_table[e].inline_ = true;
    entity_table.add_declaration(e, n);
    last_declared = e;
    return special_member_body(n, body);
}

/*
 * [dcl.fct.default]/6: "Except for member functions of templated classes,
 * the default arguments in a member function definition that appears
 * outside of the class definition are added to the set of default
 * arguments provided by the member function declaration in the class
 * definition; the program is ill-formed if a default constructor
 * ([class.default.ctor]), copy or move constructor ([class.copy.ctor]), or
 * copy or move assignment operator ([class.copy.assign]) is so declared."
 * Those of the out-of-class definition n of constructor k of class c,
 * analysed as the class's own in its scope (as member_redeclaration's).
 */
AnalysisResult SemanticAnalysis::added_special_defaults(SyntaxRef n,
                                                        EntityIndex c,
                                                        EntityIndex k)
{
    const struct Type &f = type_table[entity_table[k].type.unqualified()];
    bool was_default = trailing_default_arguments(k) == f.parameter_count;
    bool was_copy = copy_or_move_constructor(c, k);
    uint32_t first_before = entity_table[k].details().first_default;
    uint32_t count_before = entity_table[k].details().default_arguments;
    AnalysisResult r = AnalysisResult::WellFormed;
    {
        ScopedValue keep_declared(last_declared, k);
        ScopedValue<EntityIndex> in_class(current_scope, c);
        ScopedValue<bool> as_member(analysing_member_defaults, true);
        r = default_arguments(n, k, Entity::Kind::Function);
    }
    if (r != AnalysisResult::WellFormed) {
        entity_table[k].unknown_defaults = true;
        return r;
    }
    if ((!was_default && trailing_default_arguments(k) == f.parameter_count) ||
        (!was_copy && copy_or_move_constructor(c, k))) {
        /* (the constructor stays what the class declared: [impl.clang]
           its copies are the implicit copy constructor's) */
        entity_table.set(entity_table[k], &EntityDetails::first_default,
                         first_before);
        entity_table.set(entity_table[k], &EntityDetails::default_arguments,
                         count_before);
        return ill_formed(n,
                          "a default argument added outside the class shall "
                          "not make a default, copy or move constructor",
                          "dcl.fct.default");
    }
    return AnalysisResult::WellFormed;
}

/* the prvalue of class type type whose result object the node
   initializes */
static void class_prvalue(QualifiedType type, Constness evaluation,
                          SemanticIndex node, ExpressionMeaning &m)
{
    m = ExpressionMeaning();
    m.type = QualifiedType::make(type.unqualified(), cv_none);
    m.category = ValueCategory::Prvalue;
    m.evaluation = evaluation;
    if (m.evaluation == Constness::Constant)
        m.evaluation = Constness::NotConstant;
    m.node = node;
}

/*
 * [expr.type.conv]/2: "Otherwise, the expression is a prvalue of the
 * specified type whose result object is direct-initialized with the
 * initializer."  For a class with constructors, ( expression-list_opt )
 * and {}; a class without them only copied from its own type.
 */
AnalysisResult SemanticAnalysis::class_conversion(SyntaxRef n, EntityIndex c,
                                                  ExpressionMeaning &m)
{
    QualifiedType type = entity_table[c].type;
    require_complete(c);
    if (!entity_table[c].details().size && !entity_table[c].defined &&
        substituting)
        /* /1: "the specified type shall not be an incomplete type" but
           void (a substitution failure: requires { std::tuple_size<T>(); }) */
        return ill_formed(n, "a type conversion to an incomplete class",
                          "expr.type.conv");
    /* ([temp.inst]/1: a specialization whose implicit instantiation this
       declaration found ill-formed, reported there) */
    if (!entity_table[c].details().size) {
        InstantiationRef made = entity_table[c].instantiation;
        if (made && instantiations[made].class_ill_formed &&
            instantiations[made].failed_in == current_declaration)
            return ill_formed(n,
                              "a type conversion to a class specialization "
                              "whose instantiation is ill-formed",
                              "temp.inst");
        return not_supported_because(
            n, "expr.type.conv", "a type conversion to a class with no size");
    }
    OwnedArray<ExpressionMeaning> arguments;
    InitializedValue value;
    AnalysisResult r = AnalysisResult::WellFormed;
    InitializerParts written = InitializerParts::after(n, 1);
    if (SyntaxElement braced = written.braced_list()) {
        r = list_initialization(braced, type, true, value);
    } else {
        OwnedArray<SyntaxElement> as_written;
        if (written.list) {
            Optional<OwnedArray<SyntaxElement> &> keep;
            require_complete(c);
            if (entity_table[c].details().first_constructor || is_aggregate(c))
                keep = as_written;
            VTRY_SET(r,
                     expression_list_meanings(written.list, arguments, keep));
        } else if (!written) {
            return not_supported_because(
                n, "expr.type.conv",
                "a type conversion with neither an expression-list nor braces");
        }
        Optional<const OwnedArray<SyntaxElement> &> lists;
        if (!as_written.empty())
            lists = as_written;
        return class_direct_initialization(n, c, arguments, m, lists);
    }
    if (r == AnalysisResult::WellFormed)
        class_prvalue(type, value.evaluation, value.node, m);
    return r;
}

bool SemanticAnalysis::derived_from(EntityIndex derived, EntityIndex base)
{
    bool ambiguous = false;
    return static_cast<bool>(base_step(derived, base, ambiguous));
}

/* whether class c has a constructor template and source is another
   specialization of the class template c is a specialization of */
bool SemanticAnalysis::sibling_specialization_constructor(
    EntityIndex c, EntityIndex source) const
{
    const Entity &sc = entity_table[source];
    const Entity &tc = entity_table[c];
    if (!tc.details().constructor_templates || !sc.instantiation ||
        !tc.instantiation || sc.instantiation == tc.instantiation)
        return false;
    EntityIndex target_template =
        instantiations[tc.instantiation].template_entity;
    if (instantiations[sc.instantiation].template_entity != target_template)
        return false;
    /* one of the constructor templates takes the class template's own
       specializations (BigInt(const BigInt<O> &)), not a span or an array
       (base::Vector's) */
    const RecordChains &chains = held_templates();
    for (uint32_t i = chains.first(tc.details().constructor_templates); i;
         i = chains.after(i)) {
        const FunctionTemplate &f =
            function_templates[TemplateRef::from_number(i)];
        TypeIndex ft = entity_table[f.entity].type.unqualified();
        if (type_table[ft].parameter_count < 1)
            continue;
        TypeIndex p0 = type_table.parameters(ft)[0].unqualified();
        if (type_table[p0].kind == Type::Kind::LvalueReference ||
            type_table[p0].kind == Type::Kind::RvalueReference)
            p0 = type_table[p0].operand.unqualified();
        EntityIndex pc = type_table[p0].entity;
        if (pc && entity_table[pc].instantiation &&
            instantiations[entity_table[pc].instantiation].template_entity ==
                target_template)
            return true;
    }
    return false;
}

/*
 * [expr.type.conv]/2: "the expression is a prvalue of the specified type
 * whose result object is direct-initialized with the initializer", the
 * initializer ( expression-list_opt ); also [expr.static.cast]/4's "T t(E);"
 * for a class T.
 */
AnalysisResult SemanticAnalysis::class_direct_initialization(
    SyntaxRef n, EntityIndex c, OwnedArray<ExpressionMeaning> &arguments,
    ExpressionMeaning &m,
    Optional<const OwnedArray<SyntaxElement> &> written_arguments)
{
    QualifiedType type = entity_table[c].type;
    require_complete(c);
    if (!entity_table[c].details().size)
        return not_supported_because(
            n, "expr.type.conv",
            "a direct initialization of a class with no size");
    /* [dcl.init]/17.6.1 (C++17): "If the initializer expression is a
       prvalue and the cv-unqualified version of the source type is the same
       class as the class of the destination, the initializer expression is
       used to initialize the destination object": T(T(x)), auto(T(x)) are
       that prvalue, whatever T's copy and move constructors are */
    if (arguments.size() == 1 && arguments[0].node &&
        arguments[0].category == ValueCategory::Prvalue &&
        tokens.files.behavior.edition >= StandardEdition::Cplusplus17 &&
        arguments[0].type.unqualified() == type.unqualified() &&
        !(written_arguments &&
          written_arguments.value()[0].is(SyntaxKind::BracedInitList))) {
        m = arguments[0];
        return AnalysisResult::WellFormed;
    }
    if (arguments.size() == 1 && arguments[0].node &&
        tokens.files.behavior.edition >= StandardEdition::Cplusplus17 &&
        type_table[arguments[0].type.unqualified()].kind ==
            Type::Kind::ClassType &&
        type_table[arguments[0].type.unqualified()].entity != c &&
        /* [dcl.init]/17.6.2.2, [over.match.best]/2: a constructor
           that takes the argument's class (X(IC) = delete) beats the copy
           or move constructor reached by a conversion function, so the
           constructor call decides, not the conversion function's result */
        !constructor_takes_class(
            c, type_table[arguments[0].type.unqualified()].entity) &&
        /* a constructor template taking another specialization of the
           class's own template (BigInt(const BigInt<O> &)) is that
           constructor, [over.match.best]: not the conversion function */
        !sibling_specialization_constructor(
            c, type_table[arguments[0].type.unqualified()].entity) &&
        /* a class derived from c: the copy or move constructor binds it
           ([dcl.init]/17.6.2), conversion functions are not looked at */
        !derived_from(type_table[arguments[0].type.unqualified()].entity, c)) {
        ConversionSequence found;
        bool cannot_tell = false;
        bool convert = false;
        if (conversion_function_to_class(arguments[0], type, found,
                                         cannot_tell)) {
            ConversionSequence s = class_sequence(arguments[0], type, true);
            convert = s.kind == ConversionSequence::Form::UserDefined &&
                      !s.ambiguous && s.function == found.function;
        } else {
            bool ambiguous = false, unknown = false;
            EntityIndex fn = conversion_function_for(arguments[0], type, true,
                                                     ambiguous, unknown);
            convert =
                fn && entity_table[fn].explicit_ && !ambiguous && !unknown;
        }
        if (convert) {
            ExpressionMeaning conv = arguments[0];
            VTRY_VALUE(converted,
                       conversion_function_call(n, conv, type, true));
            if (converted && conv.type.unqualified() == type.unqualified()) {
                if (conv.category == ValueCategory::Prvalue) {
                    m = conv;
                    return AnalysisResult::WellFormed;
                }
                /* [over.match.copy]/(1.2): the explicit conversion
                   function binds the copy or move constructor's reference
                   parameter, so the glvalue it yields is what is copied;
                   [dcl.init]/17.6.2.2: a viable constructor leaves no
                   parenthesized aggregate initialization */
                if (is_aggregate(c) ||
                    !entity_table[c].details().first_constructor)
                    arguments[0] = conv;
            }
        }
    }
    InitializedValue value;
    AnalysisResult r = AnalysisResult::WellFormed;
    if (arguments.size() == 1 && written_arguments &&
        written_arguments.value()[0].is(SyntaxKind::BracedInitList) &&
        is_aggregate(c)) {
        /* [dcl.init]/17.6.2.1: T({...}) of an aggregate: its copy or move
           constructor is viable, the list initializing the parameter's
           temporary ([over.ics.list]/9), before any parenthesized aggregate
           initialization; [impl.clang] the move elided, so the object is
           the list's */
        CopySelection move = select_copy_constructor(c, true, false);
        if (!move.known ||
            (move.constructor && entity_table[move.constructor].deleted))
            return not_supported_because(
                n, "dcl.init",
                "a braced list moved into a class whose move constructor is "
                "deleted or not known");
        VTRY_SET(r, list_initialization(written_arguments.value()[0], type,
                                        false, value));
        if (r == AnalysisResult::WellFormed)
            class_prvalue(type, value.evaluation, value.node, m);
        return r;
    }
    /* (inherited constructor templates are constructors too) */
    bool constructors = entity_table[c].details().first_constructor ||
                        entity_table[c].details().constructor_templates;
    if (!constructors && arguments.empty()) {
        /* [dcl.init]/8.2: value-initialization of a class without a
           user-provided default constructor zero-initializes it (the
           implicit one is trivial: no constructor entity); the empty
           list's elements are the same zeros ([dcl.init.aggr]/5.2),
           and the same errors (a reference member, a deleted default
           constructor) */
        if (default_constructor_deleted(c)) {
            /* (8.2): "if T has a non-trivial default constructor [or
               one defined as deleted], the object is
               default-initialized": the deleted function called.
               C++03 reports it at the class */
            /* C++03 (CWG543): value-initialization calls the implicit
               default constructor only when it is not trivial; [impl.clang]
               its definition's error is the class's */
            if (!tokens.files.behavior.has(LanguageFeature::RvalueReferences)) {
                bool reference = false;
                for (EntityIndex member_index : members_of(entity_table[c])) {
                    Type::Kind k = type_table[entity_table[member_index]
                                                  .type.unqualified()]
                                       .kind;
                    if (entity_table[member_index].nonstatic_member &&
                        (k == Type::Kind::LvalueReference ||
                         k == Type::Kind::RvalueReference))
                        reference = true;
                }
                /* [impl.clang] a subobject without a default constructor:
                   none matches, an error here */
                const Cxx03IllFormedDefault *d = cxx03_ill_formed_default(c);
                bool trivial = !reference && cxx03_trivial_default(c);
                if (!trivial && d && !d->by_subobject &&
                    cxx03_default_used(c)) {
                    /* (reported: the uses of the prvalue still analysed) */
                    ExpressionMeaning zero;
                    zero.type = type;
                    class_prvalue(type, value.evaluation,
                                  expression_node(SemanticNode::Kind::Zero,
                                                  zero, n.first_token()),
                                  m);
                    return AnalysisResult::WellFormed;
                }
                if (trivial) {
                    OwnedArray<SyntaxElement> none;
                    r = list_initialization_of(n, none, type, true, value);
                    if (r == AnalysisResult::WellFormed)
                        class_prvalue(type, value.evaluation, value.node, m);
                    return r;
                }
            }
            return ill_formed(n,
                              "value-initialization calls the default "
                              "constructor, which is defined as deleted",
                              "dcl.init");
        }
        OwnedArray<SyntaxElement> none;
        r = list_initialization_of(n, none, type, true, value);
    } else if (!constructors) {
        /* T(x): "the type conversion expression is equivalent to the
           corresponding cast expression" ([expr.type.conv]/2): of the
           class's own type or of a class derived from it, a copy (of the
           base class subobject, as the declaration T t(x) is); C++20's
           parenthesized aggregate initialization is not analysed */
        bool ambiguous = false;
        /* (one of a class with conversion functions: T t(x) chooses the
           copy constructor with x converted, [over.match.copy] as
           direct-initialization does) */
        bool converts = false;
        if (arguments.size() == 1) {
            const struct Type &from =
                type_table[arguments[0].type.unqualified()];
            converts = from.kind == Type::Kind::ClassType &&
                       entity_table[from.entity].defined &&
                       has_conversion_functions(from.entity);
        }
        if (!converts &&
            (arguments.size() != 1 ||
             (arguments[0].type.unqualified() != type.unqualified() &&
              (type_table[arguments[0].type.unqualified()].kind !=
                   Type::Kind::ClassType ||
               !base_step(type_table[arguments[0].type.unqualified()].entity, c,
                          ambiguous))))) {
            if (is_aggregate(c) && written_arguments &&
                tokens.files.behavior.has(
                    LanguageFeature::ThreeWayComparisonOperator)) {
                r = parenthesized_values(n, type, arguments,
                                         written_arguments.value(), value);
            } else if (arguments.size() == 1 &&
                       type_table[arguments[0].type.unqualified()].kind ==
                           Type::Kind::ClassType &&
                       !entity_table[type_table[arguments[0].type.unqualified()]
                                         .entity]
                            .defined) {
                return not_supported_because(
                    n, "expr.type.conv",
                    "a parenthesized initialization of a class without "
                    "constructors from an incomplete class");
            } else {
                /* [class.copy.ctor]/6: its constructors are the implicit
                   copy (and default) constructor, which nothing else
                   converts to; [dcl.init]/17.6.2 */
                return ill_formed(n,
                                  "no constructor of a class without "
                                  "user-declared constructors initializes "
                                  "it from these arguments",
                                  "dcl.init");
            }
        } else {
            r = initialize_with(n, arguments[0], type, InitForm::Direct)
                    .into(value);
        }
    } else if (is_aggregate(c) && arguments.empty()) {
        /* T() of an aggregate with default member initializers:
           [dcl.init]/9 value-initialization zero-initializes the object
           and then default-initializes it with the implicit, non-trivial
           default constructor.  When every member has an initializer and
           no base class holds data the zeros are overwritten, so the
           constructor alone gives the value; otherwise the construct node
           is marked (op 1) to zero the object first */
        const Entity &x = entity_table[c];
        bool overwritten = !x.details().base_count;
        for (EntityIndex member_index : members_of(x))
            if (!entity_table[member_index].details().default_initializer)
                overwritten = false;
        r = construct(n, type, arguments, {}, value, false, written_arguments);
        if (r == AnalysisResult::WellFormed && !overwritten) {
            if (semantics[value.node].kind != SemanticNode::Kind::Construct)
                return not_supported_because(
                    n, "dcl.init",
                    "a value-initialization that is not a constructor call");
            value.node = semantics.with(
                value.node, [&](SemanticNode &changed) { changed.op = 1; });
        }
    } else if (is_aggregate(c) &&
               (arguments.size() != 1 ||
                arguments[0].type.unqualified() != type.unqualified())) {
        /* [dcl.init]/17.6.2.2 (C++20 P0960R3): parenthesized aggregate
           initialization */
        if (written_arguments &&
            tokens.files.behavior.has(
                LanguageFeature::ThreeWayComparisonOperator)) {
            r = parenthesized_values(n, type, arguments,
                                     written_arguments.value(), value);
        } else {
            return not_supported_because(
                n, "expr.type.conv",
                "a parenthesized aggregate initialization");
        }
    } else {
        r = construct(n, type, arguments, {}, value, false, written_arguments);
        if (r == AnalysisResult::WellFormed && arguments.empty())
            value.node = mark_value_initialization(value.node);
    }
    if (r == AnalysisResult::WellFormed)
        class_prvalue(type, value.evaluation, value.node, m);
    return r;
}

/* [dcl.init]/16.6.2.2: the aggregate type from the values of
   ( expression-list ), where narrowing is allowed; one with a braced list
   among them goes through the list's rules */
AnalysisResult SemanticAnalysis::parenthesized_values(
    SyntaxRef n, QualifiedType type, OwnedArray<ExpressionMeaning> &arguments,
    const OwnedArray<SyntaxElement> &written, InitializedValue &result)
{
    for (SyntaxElement w : written)
        if (w.is(SyntaxKind::BracedInitList))
            return class_list_initialization(n, written, type, true, result);
    /* (a reference member's temporary: the list's path has its storage) */
    const Entity &x = entity_table[type_table[type.unqualified()].entity];
    for (EntityIndex member_index : members_of(x)) {
        Type::Kind k =
            type_table[entity_table[member_index].type.unqualified()].kind;
        if (k == Type::Kind::LvalueReference ||
            k == Type::Kind::RvalueReference)
            return class_list_initialization(n, written, type, true, result);
    }
    return parenthesized_aggregate_initialization(n, type, arguments, result);
}

const SemanticAnalysis::Cxx03IllFormedDefault *
SemanticAnalysis::cxx03_ill_formed_default(EntityIndex c) const
{
    for (const Cxx03IllFormedDefault &d : cxx03_ill_formed_defaults)
        if (d.entity == c)
            return &d;
    return {};
}

bool SemanticAnalysis::cxx03_default_used(EntityIndex c)
{
    /* a body analysed quietly (not used: [temp.inst]/4) is no use */
    if (quiet_member_bodies)
        return false;
    for (Cxx03IllFormedDefault &d : cxx03_ill_formed_defaults)
        if (d.entity == c) {
            /* [impl.clang] reported once, at the class */
            if (!d.reported)
                static_cast<void>(
                    ill_formed(d.specifier,
                               "the implicit default constructor's definition "
                               "is ill-formed: a subobject has no default "
                               "constructor or a reference or const member is "
                               "not initialized",
                               "class.ctor"));
            d.reported = true;
            use_ill_formed(d.specifier);
            return true;
        }
    return false;
}

bool SemanticAnalysis::cxx03_copy_used(EntityIndex c)
{
    if (quiet_member_bodies)
        return false;
    for (Cxx03IllFormedDefault &d : cxx03_ill_formed_copies)
        if (d.entity == c) {
            /* [impl.clang] reported once, at the class; an unevaluated
               operand or a constructibility trait defines nothing */
            if (unevaluated || constructible_trait_depth)
                return true;
            if (!d.reported)
                static_cast<void>(
                    ill_formed(d.specifier,
                               "the implicit copy constructor's definition is "
                               "ill-formed: a subobject's copy constructor is "
                               "inaccessible or cannot copy it",
                               "class.copy.ctor"));
            d.reported = true;
            use_ill_formed(d.specifier);
            return true;
        }
    return false;
}

bool SemanticAnalysis::cxx03_assignment_used(EntityIndex c)
{
    if (quiet_member_bodies)
        return false;
    for (Cxx03IllFormedDefault &d : cxx03_ill_formed_assignments)
        if (d.entity == c) {
            /* [impl.clang] reported once, at the class; an unevaluated
               operand defines nothing ([basic.def.odr]) */
            if (unevaluated)
                return true;
            /* (the use that defines it is rejected too [impl.clang],
               its declaration kept) */
            if (!d.reported) {
                static_cast<void>(ill_formed(
                    d.specifier,
                    "the implicit copy assignment operator's definition is "
                    "ill-formed: a subobject's copy assignment operator is "
                    "inaccessible, deleted or ambiguous",
                    "class.copy.assign"));
                record_recovered_error();
            }
            d.reported = true;
            use_ill_formed(d.specifier);
            return true;
        }
    return false;
}

} // namespace cplusplus
