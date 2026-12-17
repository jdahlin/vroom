/*
 * friend-template.cpp: [temp.friend] friend templates: a function template or
 * class template declared a friend by a template-declaration in a class
 * (the non-template friends, and the specializations a non-template friend
 * declaration names, are class/friend.cpp's).
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/syntax-parts.h"

namespace cplusplus
{

/*
 * [temp.friend]/1: "A friend of a class or class template can be a function
 * template or class template, a specialization of a function template or
 * class template, or a non-template function or class": template<...>
 * friend R f(P); in class c.  The template is declared (or redeclared) in
 * the innermost enclosing namespace of c ([namespace.memdef]/3) as by a
 * template-declaration there, and all its specializations are friends.  (The
 * name is then visible to ordinary lookup there, which [namespace.memdef]/3
 * hides until a declaration in the namespace. A definition in the class
 * ([temp.friend]/2) is instantiated in that class's lexical scope.
 * Members of dependent types ([temp.friend]/4) are dependent_member_friend's;
 * a constraint that names an enclosing template's parameter makes the
 * template one of its own per specialization ([temp.friend]/9).
 */
/*
 * template<...> friend class-key identifier ;  [temp.friend]/1: "A friend
 * of a class or class template can be a ... class template"; /2: "a friend
 * class template may not be defined in a class or class template" (as
 * [class.friend]/2, decl-specifier.cpp); /3: "all specializations of that
 * template, whether they are implicitly instantiated, partially specialized
 * or explicitly specialized, are friends".  As a friend class
 * ([namespace.memdef]/3), the prior declaration is looked for in the
 * innermost enclosing namespace only, and with none the template is the
 * one of that name declared there later.  seq is the decl-specifier-seq.
 */
AnalysisResult SemanticAnalysis::friend_class_template(sema::Class c,
                                                       TemplateDeclaration n,
                                                       SyntaxElement seq)
{
    SyntaxElement elaborated = {};
    bool other_type = false;
    for (SyntaxElement x : seq.elements()) {
        if (x.is(SyntaxKind::GnuAttributeSpecifier) ||
            attributes_without_effect(x) || x.is(StandardKeyword::Friend))
            continue;
        if (x.is(SyntaxKind::ElaboratedTypeSpecifier) && !elaborated) {
            elaborated = x;
            continue;
        }
        if (is_keyword(x, StandardKeyword::Const) ||
            is_keyword(x, StandardKeyword::Volatile))
            /* [class.friend]/3: the forms have no cv-qualifier */
            return ill_formed_at_token(x.token(),
                                       "a friend declaration that does not "
                                       "declare a function has no "
                                       "cv-qualifier",
                                       "class.friend");
        /* a type-specifier that is no elaborated-type-specifier: a
           simple-type-specifier or typename-specifier (a keyword other than
           typename has no rules here) */
        if (x.is_token() &&
            syntax_parser.keyword_of(tokens[x.token()]) !=
                StandardKeyword::None &&
            !is_keyword(x, StandardKeyword::Typename))
            return not_supported_because(
                n, "temp.friend",
                "a friend class template with a keyword type specifier");
        other_type = true;
    }
    if (elaborated && other_type)
        return not_supported_because(n, "temp.friend",
                                     "a friend template with both an "
                                     "elaborated and another type specifier");
    /* [temp.pre]/2: "The declaration in a template-declaration (if any)
       shall declare or define a function, a class, or a variable": template
       <class U> friend S<U>; declares none */
    if (!elaborated)
        return ill_formed(seq,
                          "a friend class template is declared by an "
                          "elaborated-type-specifier",
                          "temp.pre");
    if (!is_class_key(leading_keyword(elaborated)))
        return not_supported_because(
            n, "temp.friend",
            "a friend class template declared with the key enum");
    if (elaborated.size() == 2 &&
        first_element(elaborated.elements(1)).is(SyntaxKind::SimpleTemplateId))
        /* /7: "Friend declarations shall not declare partial
           specializations." */
        return ill_formed(elaborated,
                          "friend declarations shall not declare partial "
                          "specializations",
                          "temp.friend");
    if (elaborated.size() == 3 &&
        first_element(elaborated.elements(2)).is_identifier())
        return qualified_friend_class_template(c, n, elaborated);
    if (elaborated.size() != 2 ||
        !first_element(elaborated.elements(1)).is_identifier())
        return not_supported_because(
            n, "temp.friend",
            "a friend class template not named by a single identifier");
    uint32_t name =
        tokens.identifier(first_element(elaborated.elements(1)).token());
    /* [namespace.memdef]/3: the lookup for an earlier declaration considers
       the enclosing classes, up to the innermost enclosing namespace: a
       member class template of c or of a class around it is the friend */
    for (sema::Scope k = c; entity_table[k].kind == Entity::Kind::ClassType;
         k = k.parent(*this))
        if (EntityIndex member = entity_table.find(k, name))
            if (class_template_of(declared_or_none(member))) {
                befriend_template(
                    c, declared_of(
                           function_templates[class_template_of(
                                                  declared_or_none(member))]
                               .entity));
                return AnalysisResult::WellFormed;
            }
    EntityIndex space = c.scope(*this).innermost_namespace(*this);
    /* ([ext.microsoft] clang looks for the template outside the namespace
       too: refused when a scope around it has the name) */
    bool microsoft_outer = false;
    if (tokens.files.behavior.microsoft_extensions)
        for (sema::Scope outer = declaring_scope(space); !outer.global();
             outer = outer.parent(*this))
            if (entity_table.find(outer, name))
                microsoft_outer = true;
    if (tokens.files.behavior.microsoft_extensions &&
        entity_table.find(EntityIndex{}, name) && space)
        microsoft_outer = true;
    if (entity_table[space].unknown_names || microsoft_outer)
        return not_supported_because(
            n, "temp.friend",
            "a friend class template in a namespace with unknown names");
    if (EntityIndex prior = entity_table.find(space, name)) {
        /* a class template of the namespace: its name is held
           (class_template_of); anything else bound there is not analysed */
        if (!class_template_of(declared_or_none(prior)) ||
            entity_table.bound_by_using(space, name))
            return not_supported_because(n, "temp.friend",
                                         "a friend class template whose name "
                                         "is not just a class template");
    }
    /* every specialization of the class template of that name: a
       specialization is a class of the template's scope with its name
       (friend_names) */
    befriend_by_name(c, scope_at(space), name);
    return AnalysisResult::WellFormed;
}

/* the class-name or simple-template-id a nested-name-specifier ends with
   (the last component before its last ::), and whether an earlier
   component is a simple-template-id */
static SyntaxElement last_component(SyntaxElement nested, bool &earlier_id)
{
    SyntaxElement last = {};
    earlier_id = false;
    for (SyntaxElement x : nested.elements()) {
        if (x.is(PreprocessingOpOrPunc::ColonColon) ||
            x.is(StandardKeyword::Template))
            continue;
        if (last && last.is(SyntaxKind::SimpleTemplateId))
            earlier_id = true;
        last = x;
    }
    return last;
}

/* template<...> friend class-key C<...>::identifier ; where C's arguments
   name no parameter of the head: the member class template of C */
AnalysisResult
SemanticAnalysis::friend_member_template(sema::Class c, TemplateDeclaration n,
                                         SyntaxElement elaborated)
{
    VTRY_VALUE(ns,
               nested_name_specifier(first_element(elaborated.elements(1))));
    EntityIndex prior = {};
    if (!ns.entity.global() && !ns.dependent && elaborated.size() == 3 &&
        first_element(elaborated.elements(2)).is_identifier() &&
        entity_table[ns.entity].kind == Entity::Kind::ClassType)
        prior = entity_table.find(
            ns.entity,
            tokens.identifier(first_element(elaborated.elements(2)).token()));
    if (!prior || !class_template_of(declared_or_none(prior)))
        return not_supported_because(n, "temp.friend",
                                     "a friend member template of a class "
                                     "that declares no class template of its "
                                     "name");
    befriend_template(
        c, declared_of(
               function_templates[class_template_of(declared_or_none(prior))]
                   .entity));
    return AnalysisResult::WellFormed;
}

/*
 * template<...> friend class-key nested-name-specifier identifier ;
 *
 * A nested-name-specifier that ends with a simple-template-id is /4's
 * member of a dependent type (dependent_member_friend).  "The friend
 * declaration shall ... specify a type with an elaborated-type-specifier,
 * ... with a nested-name-specifier ending with a simple-template-id": one
 * that names a dependent type further in (A<T>::B::C, CWG1918) is
 * ill-formed.
 *
 * Otherwise a class template of another scope, a member template of a
 * class or a namespace (template<class> friend struct C::D;):
 * [dcl.type.elab]/1, [dcl.meaning]: a qualified name refers to a template
 * declared before in that scope; all its specializations are friends (/3).
 */
AnalysisResult SemanticAnalysis::qualified_friend_class_template(
    sema::Class c, TemplateDeclaration n, SyntaxElement elaborated)
{
    if (!first_element(elaborated.elements(1))
             .is(SyntaxKind::NestedNameSpecifier))
        return not_supported_because(
            n, "temp.friend",
            "a qualified friend class template with no nested-name-specifier");
    bool earlier_id = false;
    SyntaxElement last =
        last_component(first_element(elaborated.elements(1)), earlier_id);
    if (last.is(SyntaxKind::SimpleTemplateId))
        return dependent_member_friend(c, n, elaborated, last);
    if (earlier_id) {
        entity_table[c].access_unchecked = true;
        return recovered_error_at(
            first_element(elaborated.elements(1)).first_token(),
            "the nested-name-specifier of a friend member of a dependent type "
            "ends with a simple-template-id",
            "temp.friend");
    }
    for (SyntaxElement x : first_element(elaborated.elements(1)).elements())
        if (!x.is_token() && !x.is_identifier())
            /* decltype(...):: */
            return not_supported_because(
                n, "temp.friend",
                "a friend template with a decltype nested-name-specifier");
    VTRY_VALUE(ns,
               nested_name_specifier(first_element(elaborated.elements(1))));
    /* (entity 0 is the global namespace: friend struct ::C) */
    sema::Scope scope = ns.entity;
    if (ns.dependent || (!scope.namespace_scope(*this) &&
                         entity_table[scope].kind != Entity::Kind::ClassType))
        return not_supported_because(n, "temp.friend",
                                     "a qualified friend class template in a "
                                     "dependent or unknown scope");
    uint32_t name =
        tokens.identifier(first_element(elaborated.elements(2)).token());
    EntityIndex prior = entity_table.find(scope, name);
    if (!prior && scope.namespace_scope(*this)) {
        /* [namespace.def]/6: a member of an inline namespace of the
           namespace is found by a qualified name of it
           (::nlohmann::json_pointer, declared in an inline namespace) */
        LookupResult q = lookup_qualified(scope, name, LookupFilter::Any);
        EntityIndex found = index_of(q.entity);
        if (!found)
            found = index_of(q.unknown_entity);
        if (found && class_template_of(declared_or_none(found))) {
            befriend_template(
                c, declared_of(function_templates[class_template_of(
                                                      declared_or_none(found))]
                                   .entity));
            return AnalysisResult::WellFormed;
        }
    }
    if (!prior || !class_template_of(declared_or_none(prior)) ||
        entity_table.bound_by_using(scope, name))
        return not_supported_because(n, "temp.friend",
                                     "a qualified friend class template naming "
                                     "no declared class template");
    befriend_by_name(c, scope, name);
    return AnalysisResult::WellFormed;
}

/*
 * [temp.friend]/4: "A template friend declaration may declare a member of a
 * dependent type to be a friend.  The friend declaration shall declare a
 * function or specify a type with an elaborated-type-specifier, in either
 * case with a nested-name-specifier ending with a simple-template-id, C,
 * whose template-name names a class template.  The template parameters of
 * the template friend declaration shall be deducible from C.  In this case,
 * a member of a specialization S of the class template is a friend of the
 * class granting friendship if deduction of the template parameters of C
 * from S succeeds, and substituting the deduced template arguments into the
 * friend declaration produces a declaration that would be a valid
 * redeclaration of the member of the specialization."
 *
 * declaration is the elaborated-type-specifier, or the member-declaration
 * of a function; id is C.  C's arguments are analysed once, in the scope of
 * the template-parameters, as a partial specialization's are
 * (class_specialization_definition); the rest is done per specialization S
 * (member_friends_of): S's arguments deduce the parameters from C's
 * ([temp.deduct.type], deduce_argument, as [temp.class.spec.match] does),
 * the declaration is analysed again with the deduced arguments, and the
 * member of S it would validly redeclare becomes the friend.  That covers
 * explicit and partial specializations of the class template: "grants
 * friendship to A<int>::B even though it is not a specialization of
 * A<T>::B".
 */
AnalysisResult
SemanticAnalysis::dependent_member_friend(sema::Class c, TemplateDeclaration n,
                                          SyntaxElement declaration,
                                          SyntaxElement id)
{
    LookupResult found;
    Optional<sema::Declared> named;
    if (!template_id_name(id, found, named) || found.ambiguous || !named)
        return not_supported_because(n, "temp.friend",
                                     "a friend member of a dependent type with "
                                     "an unresolved template-id");
    TemplateRef ct = class_template_of(declared_or_none(index_of(named)));
    if (!ct)
        return not_supported_because(
            n, "temp.friend",
            "a friend member of a dependent type of no class template");
    OwnedArray<SyntaxRef> parameters;
    AnalysisResult r = with_value(defining_class, {}, [&] {
        return template_head_parameters(n, parameters, true, true, true, true);
    });
    if (r != AnalysisResult::WellFormed)
        return r;
    /* "The template parameters ... shall be deducible from C": each
       named in an argument of C that is a deduced context
       ([temp.deduct.type]/5.7: not "a template parameter pack expansion
       that is not the last argument"; other non-deduced contexts, T::type,
       are taken as deduced) */
    OwnedArray<SyntaxElement> written;
    OwnedArray<bool> expansion;
    for (SyntaxElement x : id.elements())
        if (x.is(SyntaxKind::TemplateArgumentList) &&
            !expansion_list(x, written, expansion))
            return not_supported_because(
                n, "temp.friend",
                "a friend member of a type whose arguments cannot be listed");
    if (written.empty()) {
        OwnedArray<SyntaxElement> angled;
        between_angles(id, angled);
        for (SyntaxElement part : angled) {
            written.append(part);
            expansion.append(false);
        }
    }
    /* [ext.clang] no parameter of the template-head named in C: the head
       is a member template's own, and C names the class it is a member of
       (libc++'s template <bool> friend class transform_view<_View,
       _Fn>::__iterator;) */
    size_t unused = 0;
    bool unnamed = false;
    for (SyntaxRef parameter : parameters) {
        TokenIndex name_at = 0;
        for (TokenIndex t = parameter.first_token();
             t < tree[parameter].end_token; t++)
            if (tokens[t].kind == TokenKind::Identifier)
                name_at = t;
        if (!name_at) {
            unnamed = true;
            unused++;
            continue;
        }
        bool named_in_c = false;
        for (size_t a = 0; a < written.size(); a++) {
            /* a pack expansion: an ellipsis after the argument, or ending
               its type-id (Ts...) */
            TokenIndex last_token = tree[written[a]].end_token - 1;
            bool pack = expansion[a] || (tokens[last_token].kind ==
                                             TokenKind::OperatorOrPunctuator &&
                                         preprocessing_op_or_punc_primary(
                                             tokens[last_token].op_or_punc) ==
                                             PreprocessingOpOrPunc::Ellipsis);
            if (pack && a + 1 != written.size())
                continue;
            for (TokenIndex t = written[a].first_token();
                 t < tree[written[a]].end_token; t++)
                if (tokens[t].kind == TokenKind::Identifier &&
                    tokens.identifier(t) == tokens.identifier(name_at))
                    named_in_c = true;
        }
        if (!named_in_c)
            unused++;
    }
    if (unused == parameters.size() &&
        declaration.is(SyntaxKind::ElaboratedTypeSpecifier))
        return friend_member_template(c, n, declaration);
    if (unnamed)
        return not_supported_because(
            n, "temp.friend",
            "a friend template with an unnamed template parameter");
    if (unused)
        return ill_formed(n,
                          "the template parameters of a friend member of a "
                          "dependent type shall be deducible from its class",
                          "temp.friend");
    uint32_t index = 0, first = 0;
    sema::Scope scope;
    VTRY(sr, template_parameter_scope(n, parameters,
                                      c.scope(*this).innermost_namespace(*this),
                                      0, index, scope, first));
    OwnedArray<TemplateArgument> arguments;
    partial_arguments++;
    declaring_specializations++;
    r = template_id_arguments_in(id, ct, scope, arguments);
    partial_arguments--;
    declaring_specializations--;
    if (r != AnalysisResult::WellFormed)
        return r;
    MemberFriend f;
    f.granting = c;
    f.template_entity = function_templates[ct].entity;
    f.declaration = n;
    f.member = declaration;
    f.first_parameter = first;
    f.parameter_count = parameters.size();
    f.first_pattern = template_arguments.size();
    f.pattern_count = arguments.size();
    for (const TemplateArgument &a : arguments)
        template_arguments.append(a);
    member_friends.append(f);
    /* clang: a friend class of this form "is not supported; turning off
       access control for" the granting class, every specialization of
       it (Sema::ActOnTemplatedFriendTag, FriendDecl's unsupported
       friend) */
    if (declaration.is(SyntaxKind::ElaboratedTypeSpecifier)) {
        entity_table[c].access_unchecked = true;
        if (c.instantiated(*this))
            entity_table[specialized_template(c)].access_unchecked = true;
    }
    /* the specializations complete already */
    auto added = (member_friends.size() - 1);
    for (uint32_t i = 0; i < instantiations.size(); i++) {
        EntityIndex s = instantiations.at_index(i).specialization;
        if (instantiations.at_index(i).template_entity == f.template_entity &&
            s && entity_table[s].kind == Entity::Kind::ClassType &&
            entity_table[s].defined)
            befriend_member(added, class_of(s));
    }
    return AnalysisResult::WellFormed;
}

/* class s, a specialization of a class template, begins (complete false)
   or is complete: the members /4 friend declarations name become friends.
   A member class is named when s begins, so that its own member
   declarations, analysed inside s's, are in a friend (friend_names finds
   it by name in s); a member function when s is complete and its members
   are declared. */
void SemanticAnalysis::member_friends_of(sema::Class s, bool complete)
{
    uint32_t i = entity_table[s].instantiation.number();
    if (!i || member_friends.empty())
        return;
    EntityIndex t =
        instantiations[InstantiationRef::from_number(i)].template_entity;
    for (uint32_t k = 0; k < member_friends.size(); k++)
        if (member_friends[k].template_entity == t &&
            member_friends[k].member.is(SyntaxKind::ElaboratedTypeSpecifier) !=
                complete)
            befriend_member(k, s);
}

/*
 * member_friends[k] for specialization s: deduction, substitution, and the
 * member redeclared.  A deduction that fails, a declaration that does not
 * analyse with the deduced arguments (T::type with T = int) or that names
 * no member of s is no redeclaration and makes nothing a friend: what its
 * analysis diagnosed or refused is taken back.
 */
void SemanticAnalysis::befriend_member(uint32_t k, sema::Class s)
{
    MemberFriend f = member_friends[k];
    uint32_t record = entity_table[s].instantiation.index();
    uint32_t first_argument = instantiations.at_index(record).first_argument;
    uint32_t argument_count = instantiations.at_index(record).argument_count;
    if (argument_count != f.pattern_count)
        return;
    /* [temp.deduct.type]: the parameters from C's arguments and S's */
    OwnedArray<TemplateArgument> deduced;
    OwnedArray<bool> set;
    for (uint32_t i = 0; i < f.parameter_count; i++) {
        deduced.append(TemplateArgument());
        set.append(false);
    }
    uint32_t unknowns = deduction_unknowns;
    bool match = true;
    matching_partial = true;
    for (uint32_t i = 0; i < argument_count && match; i++) {
        const TemplateArgument x = template_arguments[f.first_pattern + i];
        const TemplateArgument y = template_arguments[first_argument + i];
        if (x.kind == TemplateArgument::KindT::Pack &&
            y.kind == TemplateArgument::KindT::Pack)
            match = deduce_pack_argument(x, y, deduced, set);
        else
            match = deduce_argument(x, y, deduced, set);
    }
    matching_partial = false;
    deduction_unknowns = unknowns;
    if (!match)
        return;
    for (uint32_t i = 0; i < f.parameter_count; i++)
        if (!set[i])
            return;
    /* the declaration with the deduced arguments, in a scope where each
       parameter's name is its argument (record_instantiation), standing
       for the namespace around the granting class */
    /* for a function, a scope in s (whose parameters the declarator then
       analyses there, [basic.lookup.qual]/3, keeping the parameters' names
       as a member template's out-of-class definition does) */
    sema::Scope outer = scope_at(f.granting).innermost_namespace(*this);
    if (!f.member.is(SyntaxKind::ElaboratedTypeSpecifier))
        outer = s;
    const sema::ScopeDeclaration scope = new_block_scope(outer);
    for (uint32_t i = 0; i < f.parameter_count; i++)
        bind_template_argument(scope, declared_of(template_parameters_of(f)[i]),
                               deduced[i]);
    size_t issued = diagnostics.messages.size();
    size_t refused = unsupported.size();
    EntityIndex member = {};
    bool member_class = false;
    {
        ScopedValue in_scope(current_scope, scope);
        ScopedValue no_class(defining_class, {});
        ScopedValue declaration(current_declaration);
        ScopedValue cv(function_cv);
        ScopedValue ref(function_ref);
        ScopedValue allowed(friend_allowed, true);
        ScopedValue<EntityIndex> member_scope(template_member_scope, scope);
        /* [class.friend]/9: "A name nominated by a friend declaration
           shall be accessible in the scope of the class containing the
           friend declaration": its names are used as the granting class's
           (typename T::type with T = the class itself, a private member) */
        ScopedValue<EntityIndex> access(access_class, f.granting);
        if (f.member.is(SyntaxKind::ElaboratedTypeSpecifier))
            member_class = redeclares_member_class(f.member, s);
        else
            member = index_of(redeclared_member_function(f.member, s));
    }
    diagnostics.discard_since(issued);
    unsupported.resize(refused);
    if (member)
        befriend(f.granting, declared_of(member));
    if (member_class)
        befriend_by_name(
            f.granting, s,
            tokens.identifier(first_element(f.member.elements(2)).token()));
}

/* class-key A<args>::B with the arguments bound: whether it names s, so
   that it would redeclare s's member class B (declared later in s's
   definition, or before) */
bool SemanticAnalysis::redeclares_member_class(SyntaxElement elaborated,
                                               sema::Class s)
{
    if (elaborated.size() != 3 ||
        !first_element(elaborated.elements(2)).is_identifier())
        return false;
    NominatedScope ns;
    return nested_name_specifier(first_element(elaborated.elements(1)))
                   .into(ns) == AnalysisResult::WellFormed &&
           ns.entity == s;
}

/* R A<args>::f(P) cv with the arguments bound: the member function of s
   it redeclares, by name, parameter-type-list, cv-qualifiers and (but for
   a constructor or destructor) return type ([over.load]/2, [class.mem]/5);
   a conversion function by its type and cv-qualifiers */
Optional<sema::Function>
SemanticAnalysis::redeclared_member_function(SyntaxElement inner, sema::Class s)
{
    uint32_t lead = leading_gnu_attributes(inner);
    Specified sp;
    if (decl_specifier_seq(first_element(inner.elements(lead)), sp, false) !=
        AnalysisResult::WellFormed)
        return {};
    QualifiedType type = sp.type;
    bool no_type = !sp.has_type;
    if (no_type)
        type = QualifiedType::make(
            type_table.fundamental(FundamentalType::Void), cv_none);
    /* [class.conv.fct]/1: a conversion function's declarator has no type
       before it; its conversion-type-id is the function's return type */
    SyntaxRef conversion = conversion_function_id_of(inner);
    if (conversion && qualified_conversion_type(inner, conversion, type) !=
                          AnalysisResult::WellFormed)
        return {};
    DeclaratorMeaning m;
    function_cv = cv_none;
    function_ref = RefQualifier::None;
    function_parameters.clear();
    friend_declarator = true;
    AnalysisResult r =
        declarator(inner, first_element(inner.elements(lead + 1)), type, m);
    friend_declarator = false;
    if (r != AnalysisResult::WellFormed || m.qualifier != s || !m.has_id ||
        type_table[type.unqualified()].kind != Type::Kind::Function)
        return {};
    Qualifiers cv = function_cv;
    RefQualifier ref = function_ref;
    if (m.destructor)
        return function_or_none(s.destructor(*this));
    if (conversion)
        /* the conversion function of that type and cv-qualifiers */
        return function_or_none(overload_of_type(
            declared_or_none(own_conversion_functions(s)), type, cv, ref));
    EntityIndex member = {};
    if (no_type)
        return function_or_none(index_of(constructor_with_parameters(s, type)));
    for (EntityIndex o = entity_table.find(s, tokens.identifier(m.id));
         o && entity_table[o].kind == Entity::Kind::Function;
         o = entity_table[o].details().next_overload)
        if (same_signature(function_of(o), type) &&
            entity_table[o].has_qualifiers(cv, ref) &&
            signature(o).result() == type_table[type.unqualified()].operand)
            member = o;
    return function_or_none(member);
}

/* whether a constraint of friend template declaration n (its template-head's
   requires-clause, or the trailing one of its declarator) names a template
   parameter of a template c is a specialization of, or is in, or a member
   of such a class: [temp.friend]/9's "constraint that depends on a
   template parameter from an enclosing template" (by name: the
   specialization's arguments are bound to those names) */
bool SemanticAnalysis::constraint_names_enclosing_parameter(
    sema::Class c, TemplateDeclaration n) const
{
    OwnedArray<uint32_t> names;
    for (sema::Scope k = c; !k.namespace_scope(*this); k = k.parent(*this)) {
        uint32_t i = entity_table[k].instantiation.number();
        if (!i || entity_table[k].kind != Entity::Kind::ClassType)
            continue;
        /* the primary template's record: its parameters' names */
        EntityIndex te =
            instantiations[InstantiationRef::from_number(i)].template_entity;
        for (uint32_t r = template_record(template_name_or_none(te)).number();
             r; r = templates_by_entity.after(r)) {
            const FunctionTemplate &t =
                function_templates[TemplateRef::from_number(r)];
            if (t.entity != te || !t.is_class || t.primary)
                continue;
            for (uint32_t q = 0; q < t.parameter_count; q++)
                names.append(
                    entity_table[template_parameter_entities[t.first_parameter +
                                                             q]]
                        .name);
        }
    }
    if (names.empty())
        return false;
    /* the names a constraint has: the template-head's (type-constraints,
       its requires-clause) and those after a requires in the declarator
       (a trailing requires-clause, to the end of the declaration: the
       body's names are the function's) */
    auto names_dependent = [&](TokenIndex from, TokenIndex to) {
        for (TokenIndex u = from; u < to; u++) {
            if (tokens[u].kind != TokenKind::Identifier)
                continue;
            uint32_t id = tokens.identifier(u);
            for (uint32_t name : names)
                if (id == name)
                    return true;
            /* a member of the templated class (T variable; using Alias =
               T;): [temp.dep.expr]/3, [temp.dep.type]/7 make it
               dependent on the enclosing parameters */
            for (sema::Scope k = c; !k.namespace_scope(*this);
                 k = k.parent(*this))
                if (entity_table[k].kind == Entity::Kind::ClassType &&
                    entity_table.find(k, id))
                    return true;
        }
        return false;
    };
    SyntaxRef head = n.template_head();
    OwnedArray<SyntaxElement> parts;
    for (SyntaxElement x : head.elements()) {
        if (x.is(SyntaxKind::TemplateParameterList)) {
            for (SyntaxElement y : x.elements())
                parts.append(y);
        } else {
            parts.append(x);
        }
    }
    for (SyntaxElement x : parts) {
        if (x.is_token())
            continue;
        /* the head's requires-clause, and a type-parameter's
           type-constraint (same_as<T> U: its first part when that is no
           class or typename); not a default template argument */
        SyntaxElement constraint = {};
        if (x.is(SyntaxKind::RequiresClause))
            constraint = x;
        else if (x.is(SyntaxKind::TypeParameter) && x.size() &&
                 !first_element(x.elements()).is_token())
            constraint = first_element(x.elements());
        if (constraint && names_dependent(constraint.first_token(),
                                          tree[constraint].end_token))
            return true;
    }
    for (TokenIndex t = tree[head].end_token; t < tree[n].end_token; t++) {
        if (syntax_parser.keyword_of(tokens[t]) != StandardKeyword::Requires)
            continue;
        TokenIndex end = tree[n].end_token;
        /* a definition: up to its body */
        SyntaxRef inner = first_element(n.elements(1));
        if (inner.is(SyntaxKind::FunctionDefinition))
            end = inner.function_definition().function_body().first_token();
        return names_dependent(t + 1, end);
    }
    return false;
}

AnalysisResult SemanticAnalysis::friend_function_template(sema::Class c,
                                                          TemplateDeclaration n,
                                                          SyntaxRef inner)
{
    /* [temp.friend]/6: "A friend template shall not be declared in a local
       class." */
    if (local_scope_of(c))
        return ill_formed(n,
                          "a friend template shall not be declared in a "
                          "local class",
                          "temp.friend");
    uint32_t lead = leading_gnu_attributes(inner);
    if (inner.is(SyntaxKind::MemberDeclaration) && inner.size() == lead + 2 &&
        first_element(inner.elements(lead)).is(SyntaxKind::DeclSpecifierSeq) &&
        first_element(inner.elements(lead + 1))
            .is(PreprocessingOpOrPunc::Semicolon))
        return friend_class_template(c, n, first_element(inner.elements(lead)));
    /* a definition with a trailing requires-clause between its declarator
       and its body ([dcl.decl]/1; function_template_definition checks it,
       trailing_constraint) */
    /* /9: "A friend function template with a constraint that depends on a
       template parameter from an enclosing template shall be a
       definition." */
    bool enclosing_constraint = constraint_names_enclosing_parameter(c, n);
    if (inner.is(SyntaxKind::MemberDeclaration) && enclosing_constraint)
        return ill_formed(n,
                          "a friend function template with a constraint "
                          "that depends on a template parameter from an "
                          "enclosing template shall be a definition",
                          "temp.friend");
    bool trailing =
        inner.is(SyntaxKind::FunctionDefinition) && inner.size() == lead + 4 &&
        first_element(inner.elements(lead + 2)).is(SyntaxKind::RequiresClause);
    if (!inner.is(SyntaxKind::MemberDeclaration,
                  SyntaxKind::FunctionDefinition) ||
        (inner.size() != lead + 3 && !trailing))
        return not_supported_because(
            n, "temp.friend",
            "a friend function template declaration of an unhandled form");
    /* [temp.friend]/1: a member function template of another class befriended:
       template <class T> friend R G::f(P); */
    if (inner.is(SyntaxKind::MemberDeclaration) &&
        !first_element(inner.elements(lead + 1)).is_token()) {
        DeclaratorParts d(first_element(inner.elements(lead + 1)));
        /* /4: a member function of a dependent type, A<T>::f; one whose
           nested-name-specifier names a dependent type further in
           (A<T>::D::g) is ill-formed */
        if (d.noptr && d.qualifier()) {
            bool earlier_id = false;
            SyntaxElement last = last_component(d.qualifier(), earlier_id);
            if (last.is(SyntaxKind::SimpleTemplateId))
                return dependent_member_friend(c, n, inner, last);
            /* ([impl.clang] the friend is dropped, the class goes on) */
            if (earlier_id)
                return recovered_error_at(d.qualifier().first_token(),
                                          "the nested-name-specifier of a "
                                          "friend member of a dependent type "
                                          "ends with a simple-template-id",
                                          "temp.friend");
        }
        if (d.noptr && d.qualifier()) {
            VTRY_VALUE(ns, nested_name_specifier(d.qualifier()));
            /* ([temp.friend]/1 with [dcl.meaning]/1: or a function
               template of the namespace its qualified name nominates) */
            bool in_namespace = inner.is(SyntaxKind::MemberDeclaration) &&
                                is_namespace(declared_or_none(ns.entity));
            if (is_class_entity(ns.entity) || in_namespace) {
                sema::Scope target = ns.entity;
                OwnedArray<SyntaxRef> parameters;
                AnalysisResult hr = with_value(defining_class, {}, [&] {
                    return template_head_parameters(n, parameters, true, true,
                                                    true, true);
                });
                if (hr != AnalysisResult::WellFormed)
                    return hr;
                /* (as friend_member_function: no closure type's member;
                   checked before the declarator, whose analysis may
                   instantiate the closure's members) */
                if (!in_namespace &&
                    entity_table[target].kind == Entity::Kind::ClassType &&
                    entity_table[target].details().lambda)
                    return closure_member_friend(n, c, class_of(target));
                uint32_t number = 0, first = 0;
                sema::Scope scope;
                VTRY(tr, template_parameter_scope(n, parameters, target, 0,
                                                  number, scope, first));
                Specified s;
                DeclaratorMeaning m;
                QualifiedType type;
                ScopedValue<EntityIndex> member_scope(template_member_scope,
                                                      scope);
                ScopedValue<bool> declarator_of_friend(friend_declarator,
                                                       in_namespace);
                Optional<sema::Scope> member_of = optional_scope(target);
                if (in_namespace)
                    member_of = {};
                AnalysisResult dr{};
                Qualifiers cv;
                RefQualifier ref{};
                {
                    ScopedValue in_scope(current_scope);
                    ScopedValue outer_cv(function_cv);
                    ScopedValue outer_ref(function_ref);
                    ScopedValue no_class(defining_class, {});
                    ScopedValue allowed(friend_allowed, true);
                    dr = function_template_declarator(
                        inner, lead, class_or_none(index_of(member_of)), scope,
                        s, m, type);
                    cv = function_cv;
                    ref = function_ref;
                }
                if (dr != AnalysisResult::WellFormed)
                    return dr;
                sema::Scope named_in = scope_at(m.qualifier);
                if (in_namespace)
                    named_in = m.namespace_qualifier;
                if (!m.has_id || named_in != target)
                    return not_supported_because(
                        n, "temp.friend",
                        "a friend member template whose declarator names "
                        "another scope");
                EntityIndex held =
                    entity_table.find(target, tokens.identifier(m.id));
                /* [namespace.udecl]/11 (clang: "cannot befriend target
                   of using declaration") */
                if (in_namespace && entity_table.bound_by_using(
                                        target, tokens.identifier(m.id)))
                    return not_supported_because(
                        n, "temp.friend",
                        "a friend template named through a "
                        "using-declaration");
                if (held && !in_namespace)
                    held = member_templates_of(declared_or_none(held));
                if (!held)
                    return not_supported_because(
                        n, "temp.friend",
                        "a friend member template the named class does not "
                        "declare");
                OwnedArray<TemplateRef> group;
                function_template_overloads(declared_or_none(held), group);
                for (TemplateRef g : group) {
                    const FunctionTemplate f = function_templates[g];
                    const Entity old = entity_table[f.entity];
                    if ((!in_namespace && old.enclosing != target) ||
                        !old.has_qualifiers(cv, ref))
                        continue;
                    if (!equivalent_template(f, n, first, parameters.size(),
                                             type))
                        continue;
                    befriend_template(c, declared_of(f.entity));
                    return AnalysisResult::WellFormed;
                }
                return not_supported_because(n, "temp.friend",
                                             "a friend member template that "
                                             "matches no member declaration");
            }
        }
    }
    last_function_template = 0;
    /* /9: "Such a constrained friend function template declaration does
       not declare the same function template as a declaration in any
       other scope": each specialization of the enclosing template defines
       a template of its own */
    ScopedValue<bool> distinct(distinct_friend_template, enclosing_constraint);
    size_t records = function_templates.size();
    AnalysisResult r{};
    {
        ScopedValue in_scope(current_scope,
                             c.scope(*this).innermost_namespace(*this));
        ScopedValue in_class(defining_class, c);
        ScopedValue allowed(friend_allowed, true);
        r = function_template_definition(n, inner);
    }
    if (r != AnalysisResult::WellFormed)
        return r;
    /* (a declaration too: its specializations' declarations are analysed
       with its friend specifier, instantiate) */
    function_templates[last_function_template].friend_class = c;
    /* (a later redeclaration keeps the in-class definition's flag) */
    if (inner.is(SyntaxKind::FunctionDefinition))
        function_templates[last_function_template].friend_defined_in_class =
            true;
    /* (a record this declaration made: one redeclaring a template declared
       before leaves that one as visible as it was) */
    if (!inner.is(SyntaxKind::FunctionDefinition) &&
        function_templates.size() != records)
        function_templates[last_function_template].friend_declaration = true;
    befriend_template(
        c, declared_of(function_templates[last_function_template].entity));
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus
