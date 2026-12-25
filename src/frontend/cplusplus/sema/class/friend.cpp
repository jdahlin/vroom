/*
 * friend.cpp: [class.friend] friends.
 *
 * [class.friend]/1: "A friend of a class is a function or class that is
 * given permission to use the private and protected member names from the
 * class.  A class specifies its friends, if any, by way of friend
 * declarations.  Such declarations give special access rights to the
 * friends, but they do not make the nominated friends members of the
 * befriending class."
 *
 * The paragraphs and where they are:
 *
 *   /1, /2, /10  the relation: befriend, friend_names, grants, in_friend_of;
 *                class-specifier.cpp's accessible() asks it.  Friendship
 *                is a pair (granting class, befriended entity): it is
 *                neither inherited nor transitive (/10) because nothing
 *                follows a base or another friend record from it.
 *   /2           "A class shall not be defined in a friend declaration":
 *                decl-specifier.cpp, where the class-specifier is.
 *   /3           the three forms of a friend declaration that declares no
 *                function: friend_type, friend_elaborated_class.
 *   /4, /5       a friend function, its linkage and the one function of an
 *                overload set it names: friend_function,
 *                friend_member_function (with implicitly_declares for a
 *                special member not declared yet), qualified_friend_function.
 *   /6, /7       a function defined in a friend declaration:
 *                friend_function, friend_function_body, lexical_parent.
 *   /8           no storage-class-specifier: friend_function.
 *   /9           access to the name nominated: the lookups here check it as
 *                any use of a name.
 *   /11          a friend declaration in a local class: local_scope_of,
 *                friend_elaborated_class, local_friend_function.
 *
 * [temp.friend]/9's non-template constrained friend is
 * constrained_friend_function; the rest of [temp.friend] (friend templates,
 * members of dependent types) is template/friend-template.cpp;
 * [class.compare.default] (a defaulted friend operator==) is
 * class/defaulted-comparison.cpp.  A class template's friends are declared
 * per specialization (instantiate_class), each granting only that
 * specialization ([temp.friend]/1).
 */
#include <array>
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/* ---- the friend relation: [class.friend]/1, /2, /10 ---------------------- */

/* [class.friend]/1: c grants friendship to e.  Every friend declaration
   that names its friend ends here, in befriend_by_name or in
   befriend_template. */
void SemanticAnalysis::befriend(sema::Class c, sema::Declared e)
{
    FriendRecord f;
    f.granting = c;
    f.befriended = e;
    friends.append(f);
}

/* [class.friend]/3, [namespace.memdef]/3: a friend class not declared yet:
   the class of this name in scope, when it is declared */
void SemanticAnalysis::befriend_by_name(sema::Class c, sema::Scope scope,
                                        uint32_t name)
{
    FriendRecord f;
    f.granting = c;
    f.scope = scope;
    f.name = name;
    friends.append(f);
}

/* [temp.friend]/1, /3: every specialization of template t (a template's
   entity) is a friend of c */
void SemanticAnalysis::befriend_template(sema::Class c, sema::Declared t)
{
    FriendRecord f;
    f.granting = c;
    f.template_entity = t;
    friends.append(f);
}

AnalysisResult SemanticAnalysis::closure_member_friend(SyntaxRef n,
                                                       sema::Class c,
                                                       sema::Class closure)
{
    for (TokenIndex t = n.first_token(); t + 2 < n.end_token(); t = t + 1)
        if (tokens[t].kind == TokenKind::Keyword &&
            syntax_parser.keyword_of(tokens[t]) == StandardKeyword::Operator &&
            is_operator(tokens[t + 1],
                        PreprocessingOpOrPunc::LeftParenthesis) &&
            is_operator(tokens[t + 2],
                        PreprocessingOpOrPunc::RightParenthesis)) {
            Optional<sema::Declared> op =
                declared_or_none(entity_table[closure].details().call_operator);
            if (op) {
                befriend(c, op.value());
                befriend_template(c, op.value());
            }
            break;
        }
    return ill_formed(n,
                      "a member of a closure type is no friend declaration's "
                      "target",
                      "expr.prim.lambda.closure");
}

/* whether the friend declaration f names e */
bool SemanticAnalysis::friend_names(const FriendRecord &f,
                                    Optional<sema::Declared> e_declared) const
{
    if (!e_declared)
        return false;
    sema::Declared e = e_declared.value();
    if (f.template_entity) {
        /* [temp.friend]/3: "A template friend declaration specifies that
           all specializations of that template ... are friends" */
        if (e_declared == f.template_entity)
            return true;
        uint32_t i = entity_table[e].instantiation.number();
        return i && instantiations[InstantiationRef::from_number(i)]
                            .template_entity == f.template_entity;
    }
    if (f.befriended)
        return f.befriended == e_declared;
    const Entity &x = entity_table[e];
    return x.kind == Entity::Kind::ClassType &&
           friend_names_class(f, x.enclosing, x.name);
}

/* whether f, a friend declaration by name, names the class called name in
   scope: also a class template whose template-head is analysed before its
   entity is declared ([class.friend]/2) */
bool SemanticAnalysis::friend_names_class(const FriendRecord &f,
                                          sema::Scope scope,
                                          uint32_t name) const
{
    return !f.befriended && !f.template_entity && f.scope == scope &&
           f.name == name;
}

/* whether class k declares e its friend.  [class.friend]/10: "Friendship is
   neither inherited nor transitive": only k's own friend declarations
   count, never those of k's bases or of k's friends. */
bool SemanticAnalysis::grants(sema::Class k, sema::Declared e) const
{
    for (const FriendRecord &f : friends)
        if (f.granting == k && friend_names(f, e))
            return true;
    return false;
}

/* whether the name used now is in a friend of class k: the function
   analysed, the class whose member-specification is, or a class or
   function around them.  [class.friend]/2: a befriended class's
   base-specifiers and member declarations, nested classes' among them
   ([class.access.nest]/1), may use k's private and protected names;
   [class.local]/1 gives a local class its function's access. */
bool SemanticAnalysis::in_friend_of(sema::Class k) const
{
    if (unrelated_access_context)
        return false;
    for (sema::Scope start : access_start_scopes(false))
        for (sema::Scope here = start; !here.namespace_scope();
             here = here.parent())
            if (grants(k, declared_of(here)))
                return true;
    return false;
}

/* ---- a friend declaration ------------------------------------------------ */

/*
 * [class.local]: the innermost enclosing non-class scope of class c when
 * that is a block scope (c is a local class, or a class nested in one), 0
 * when it is a namespace.  [class.friend]/11 restricts the lookups of a
 * friend declaration in such a class to that scope.
 */
Optional<sema::Scope> SemanticAnalysis::local_scope_of(sema::Class c) const
{
    sema::Scope k = c.scope();
    while (!k.namespace_scope() &&
           entity_table[k].kind == Entity::Kind::ClassType)
        k = k.parent();
    if (k.namespace_scope())
        return {};
    return k;
}

/* a member-declaration whose decl-specifier-seq has friend */
AnalysisResult
SemanticAnalysis::friend_declaration(sema::Class c, SyntaxRef n,
                                     OwnedArray<SyntaxRef> &bodies)
{
    ScopedValue<Optional<sema::Scope>> fallback(friend_lookup_class, {});
    return n.member_declaration().visit(Overloaded{
        [&](FunctionDefinition f) { return friend_function(c, f, bodies); },
        [&](MemberSimpleDeclaration d) {
            return friend_member_declaration(c, d, bodies);
        },
        [&](MemberDeclaration) {
            return not_supported_because(
                n, "class.friend",
                "a friend member-declaration of an unhandled kind");
        }});
}

/* a friend member-declaration that is not a function-definition: with no
   declarator it declares a type a friend ([class.friend]/3), with one a
   function */
AnalysisResult SemanticAnalysis::friend_member_declaration(
    sema::Class c, MemberSimpleDeclaration d, OwnedArray<SyntaxRef> &bodies)
{
    SyntaxRef n = d;
    uint32_t leading = leading_gnu_attributes(n);
    SyntaxTail tail(n, leading);
    if (tail.size() < 2)
        return not_supported_because(
            n, "class.friend",
            "a friend declaration with fewer than two parts");
    if (tail.size() == 2)
        return friend_type(c, n, tail[0]);
    return friend_function(c, n, bodies);
}

/* ---- a friend type: [class.friend]/2, /3 --------------------------------- */

/*
 * [class.friend]/3: "A friend declaration that does not declare a function
 * shall have one of the following forms:
 *
 *     friend elaborated-type-specifier ;
 *     friend simple-type-specifier ;
 *     friend typename-specifier ;
 *
 * ... If the type specifier in a friend declaration designates a (possibly
 * cv-qualified) class type, that class is declared as a friend; otherwise,
 * the friend declaration is ignored."  seq is the decl-specifier-seq, the
 * declaration's only part before the semicolon.  The forms put friend
 * first and allow no cv-qualifier.  [impl.clang] A simple-type-specifier of
 * several keywords (friend unsigned int;) is one type, as clang takes it;
 * before C++11 only the first form was allowed, and the others are accepted
 * there as clang's extension is.
 */
AnalysisResult SemanticAnalysis::friend_type(sema::Class c, SyntaxRef n,
                                             SyntaxElement seq)
{
    SyntaxElement elaborated = {};
    bool first = true;
    for (SyntaxElement x : seq.elements()) {
        if (x.is(SyntaxKind::GnuAttributeSpecifier) ||
            attributes_without_effect(x))
            continue;
        if (first && !is_keyword(x, StandardKeyword::Friend))
            return ill_formed(n,
                              "a friend declaration that does not declare a "
                              "function begins with friend",
                              "class.friend");
        first = false;
        if (x.is_token()) {
            TokenIndex t = x.token();
            if (is_keyword(x, StandardKeyword::Const) ||
                is_keyword(x, StandardKeyword::Volatile) ||
                syntax_parser.extension_keyword_of(tokens[t]) ==
                    ExtensionKeyword::Restrict ||
                syntax_parser.extension_keyword_of(tokens[t]) ==
                    ExtensionKeyword::Unaligned ||
                syntax_parser.extension_keyword_of(tokens[t]) ==
                    ExtensionKeyword::Atomic)
                return ill_formed_at_token(
                    t,
                    "a friend declaration that does not declare a function "
                    "has no cv-qualifier",
                    "class.friend");
            /* [class.friend]/8 (and [dcl.stc]/1's storage-class-specifiers,
               typedef, inline, constexpr: no form of /3 has them) */
            StandardKeyword k = syntax_parser.keyword_of(tokens[t]);
            if (k != StandardKeyword::None && k != StandardKeyword::Friend &&
                k != StandardKeyword::Typename && !is_simple_type_keyword(k))
                return ill_formed_at_token(
                    t,
                    "a friend declaration that does not declare a function "
                    "has only friend and a type specifier",
                    "class.friend");
        } else if (x.is(SyntaxKind::ElaboratedTypeSpecifier)) {
            elaborated = x;
        }
    }
    if (elaborated)
        return friend_elaborated_class(c, n, elaborated);
    /* friend simple-type-specifier ; or friend typename-specifier ;: the
       type is analysed as any decl-specifier-seq's */
    /* [temp.inst]/1: a specialization named as a friend (friend X<E>;
       friend N::X<E>;) is not instantiated, nothing requiring it to be
       complete (V8's friend ObjectTraits<ExternalString>, explicitly
       specialized after the class) */
    SyntaxElement id = {};
    for (SyntaxElement x : seq.elements()) {
        if (x.is(SyntaxKind::SimpleTemplateId))
            id = x;
        else if (x.is(SyntaxKind::SimpleTypeSpecifier))
            for (SyntaxElement part : x.elements())
                if (part.is(SyntaxKind::SimpleTemplateId))
                    id = part;
    }
    Specified s;
    AnalysisResult r{};
    {
        ScopedValue allowed(friend_allowed, true);
        ScopedValue naming(naming_friend);
        if (id && first_element(id.elements()).is_token()) {
            naming_friend =
                tokens.identifier(first_element(id.elements()).token());
            declaring_specializations++;
        }
        r = decl_specifier_seq(seq, s, false);
        if (id && first_element(id.elements()).is_token())
            declaring_specializations--;
    }
    if (r != AnalysisResult::WellFormed)
        return r;
    /* [impl.clang] friend enum E; of a declared enumeration: "elaborated
       enum specifier cannot be declared as a friend" (-Wfriend-enum), the
       declaration ignored ([class.friend]/3 asks for a class or a type
       naming one; a friend enumeration befriends nothing) */
    bool elaborated_enum = false;
    for (SyntaxElement x : seq.elements())
        if (x.is(SyntaxKind::ElaboratedEnumSpecifier))
            elaborated_enum = true;
    if (s.friend_ && s.has_type && elaborated_enum && !s.declares_enumeration &&
        type_table[s.type.unqualified()].kind == Type::Kind::Enumeration)
        return AnalysisResult::WellFormed;
    if (!s.friend_ || !s.has_type || s.declares_class || s.declares_enumeration)
        return not_supported_because(
            n, "class.friend",
            "a friend type declaration without a type, or with a class or "
            "enumeration definition");
    const struct Type &t = type_table[s.type.unqualified()];
    /* "otherwise, the friend declaration is ignored" (friend int;, a
       template's friend T; with T = int) */
    if (t.kind != Type::Kind::ClassType ||
        entity_table[t.entity].kind != Entity::Kind::ClassType)
        return AnalysisResult::WellFormed;
    befriend(c, declared_of(t.entity));
    return AnalysisResult::WellFormed;
}

/*
 * friend class-key ... ;  [class.friend]/2, /3 with an
 * elaborated-type-specifier.  [namespace.memdef]/3 (C++20 [namespace.memdef]
 * /3, [dcl.meaning]): "If the name in a friend declaration is neither
 * qualified nor a template-id and the declaration is a function or an
 * elaborated-type-specifier, the lookup to determine whether the entity
 * has been previously declared shall not consider any scopes outside the
 * innermost enclosing namespace."  /11: in a local class, not outside the
 * innermost enclosing non-class scope; with no prior declaration "the class
 * that is specified belongs to the innermost enclosing non-class scope".
 */
AnalysisResult SemanticAnalysis::friend_elaborated_class(sema::Class c,
                                                         SyntaxRef n,
                                                         SyntaxElement type)
{
    StandardKeyword key = leading_keyword(type);
    if (!is_class_key(key))
        return not_supported_because(
            n, "class.friend",
            "a friend elaborated type that does not use a class-key");
    /* (N::template X<args>: the template keyword before the name) */
    bool template_keyword =
        type.size() == 4 &&
        is_keyword(first_element(type.elements(2)), StandardKeyword::Template);
    if (type.size() == 3 || template_keyword) {
        /* a qualified name: [basic.lookup.elab]/3, a class declared
           before */
        TypeIndex named = 0;
        declaring_specializations++;
        /* ([temp.friend]/1: N::X<args> too names a specialization only,
           choosing no pattern: V8's friend struct
           crdtp::ProtocolTypeTraits<std::unique_ptr<Object>> in Object,
           whose partial specializations ask what Object derives from) */
        uint32_t outer_naming = naming_friend;
        SyntaxElement last = first_element(type.elements(type.size() - 1));
        if (last.is(SyntaxKind::SimpleTemplateId) &&
            first_element(last.elements()).is_token())
            naming_friend =
                tokens.identifier(first_element(last.elements()).token());
        AnalysisResult r = elaborated_type_specifier(type, named);
        naming_friend = outer_naming;
        declaring_specializations--;
        if (r != AnalysisResult::WellFormed)
            return r;
        const struct Type &record = type_table[named];
        if (record.kind != Type::Kind::ClassType ||
            entity_table[record.entity].kind != Entity::Kind::ClassType)
            return not_supported_because(n, "class.friend",
                                         "a qualified friend class that does "
                                         "not name a non-template class");
        befriend(c, declared_of(record.entity));
        return AnalysisResult::WellFormed;
    }
    if (type.size() == 2 &&
        first_element(type.elements(1)).is(SyntaxKind::SimpleTemplateId)) {
        /* [temp.friend]/1: "A friend of a class or class template can be
           ... a specialization of a function template or class template":
           the specialization named */
        TypeIndex named = 0;
        Qualifiers cv = cv_none;
        declaring_specializations++;
        /* [dcl.type.elab]/3: an elaborated-type-specifier's template-id
           names a class template's specialization, never an alias
           template's (also one an instantiation bound to a template
           template-parameter) */
        SyntaxElement template_name =
            first_element(first_element(type.elements(1)).elements());
        if (template_name.is_token() &&
            tokens[template_name.token()].kind == TokenKind::Identifier) {
            LookupResult x = lookup_unqualified(
                tokens.identifier(template_name.token()), LookupFilter::Any);
            Optional<sema::Scope> named_template =
                optional_scope(index_of(x.entity));
            if (!named_template)
                named_template = optional_scope(index_of(x.unknown_entity));
            if (alias_template_of(declared_or_none(index_of(named_template)))) {
                declaring_specializations--;
                return ill_formed(n,
                                  "an elaborated-type-specifier shall not "
                                  "name an alias template",
                                  "dcl.type.elab");
            }
        }
        uint32_t outer_naming = naming_friend;
        if (first_element(first_element(type.elements(1)).elements())
                .is_token())
            naming_friend = tokens.identifier(
                first_element(first_element(type.elements(1)).elements())
                    .token());
        AnalysisResult r = template_type(first_element(type.elements(1)), {},
                                         false, named, cv);
        naming_friend = outer_naming;
        declaring_specializations--;
        if (r != AnalysisResult::WellFormed)
            return r;
        const struct Type &record = type_table[named];
        if (record.kind != Type::Kind::ClassType ||
            entity_table[record.entity].kind != Entity::Kind::ClassType ||
            entity_table[record.entity].union_ !=
                (key == StandardKeyword::Union))
            return not_supported_because(
                n, "class.friend",
                "a friend template specialization that is no class or differs "
                "in union-ness");
        befriend(c, declared_of(record.entity));
        return AnalysisResult::WellFormed;
    }
    if (type.size() != 2 || !first_element(type.elements(1)).is_identifier())
        return not_supported_because(n, "class.friend",
                                     "a friend elaborated-type-specifier whose "
                                     "name is no simple identifier");
    uint32_t name = tokens.identifier(first_element(type.elements(1)).token());
    Optional<sema::Scope> local = local_scope_of(c);
    /* the scope the prior declaration is looked for in, and the one a
       class first declared here belongs to */
    sema::Scope space = c.scope().innermost_namespace();
    if (local)
        space = local.value();
    if (!local && entity_table[space].unknown_names)
        return not_supported_because(
            n, "class.friend",
            "a friend class in a namespace with names that are not known");
    /* (to find what the friend is: a friend declaration uses nothing) */
    LookupResult found = with_value(querying, querying + 1, [&] {
        return lookup_unqualified(name, LookupFilter::Types);
    });
    /* in a specialization, lookup does not see what was declared after the
       template ([temp.res]): a class declared there, or by an earlier
       friend declaration, is the friend by its name ([temp.friend]) */
    Optional<sema::Declared> later = space.bound(name);
    bool being_defined =
        later && entity_table[later.value()].kind == Entity::Kind::ClassType &&
        !entity_table[later.value()].details().size;
    if (found.unknown && !found.ambiguous && instantiation_depth && !local &&
        !found.entity) {
        /* (one whose base-clause makes this specialization is the friend
           itself: class Pointer : Table<int>, a member class of Table
           naming friend class Pointer) */
        if (being_defined)
            befriend(c, later.value());
        else
            befriend_by_name(c, scope_at(space), name);
        return AnalysisResult::WellFormed;
    }
    /* [class.friend]/11, [namespace.memdef]: a name the innermost
       enclosing namespace declares, by a declaration with no rules (a
       class definition refused): the friend is that class by its name,
       and the class granting friendship is not lost with it */
    if (found.unknown && !found.ambiguous && !local && !found.entity && later &&
        entity_table[later.value()].kind == Entity::Kind::None &&
        !entity_table[later.value()].held_by_template) {
        befriend_by_name(c, scope_at(space), name);
        return AnalysisResult::WellFormed;
    }
    if (found.unknown || found.ambiguous)
        return not_supported_because(
            n, "class.friend",
            "a friend class name whose lookup is unknown or ambiguous");
    if (local && found.entity && found.found_in.namespace_scope())
        /* /11: "a prior declaration is looked up without considering
           scopes that are outside the innermost enclosing non-class
           scope" (friend class X; in a local class is a local X, not ::X) */
        found.entity = {};
    if (found.entity) {
        const Entity &x = entity_table[found.entity];
        /* [dcl.type.elab]/2: "If the identifier ... resolves to a
           typedef-name ..., the elaborated-type-specifier is ill-formed";
           a template-name is no class-name either */
        if (x.kind == Entity::Kind::TypedefName ||
            x.kind == Entity::Kind::TemplateEntity)
            return ill_formed(type,
                              "the identifier of an elaborated-type-specifier "
                              "resolves to a class-name",
                              "dcl.type.elab");
        /* a class of another namespace: an enclosing one, or one a
           using-directive makes visible from a namespace that does not
           lie inside the space ([namespace.udir]/2: its names appear as
           if in the nearest namespace that encloses both, which is then
           outside the space), is not considered by the lookup either */
        bool outside = found.found_in.namespace_scope() &&
                       found.found_in != space &&
                       !scope_at(space).encloses(found.found_in);
        /* the scopes lookup considers: the innermost enclosing namespace
           (or block, /11) and the classes inside it, c and those around
           c (friend class Nested; names c's own member class) */
        bool considered = !found.found_in.namespace_scope() ||
                          (x.enclosing == space && found.found_in == space &&
                           !entity_table.bound_by_using(space, name));
        /* [namespace.udir]/2: a namespace nested in the space, named by a
           using-directive of the space (or inside it), appears as if its
           names were the space's own: found by the lookup */
        if (found.found_in.namespace_scope() && found.found_in != space &&
            scope_at(space).encloses(found.found_in) &&
            x.enclosing == found.found_in)
            considered = true;
        /* ... a base's injected-class-name is a member of those classes
           ([class.pre]/2), whichever namespace the base is of */
        for (sema::Scope k = c; k.class_scope(); k = k.parent()) {
            bool ambiguous = false;
            if (class_member_lookup(k.to_class(), name, ambiguous) ==
                    found.entity &&
                !ambiguous)
                considered = true;
        }
        if (x.kind == Entity::Kind::ClassType && considered) {
            /* [dcl.type.elab]/3: "the union class-key shall be used to
               refer to a union, and either the class or struct class-key
               shall be used to refer to a non-union class" */
            if (entity_table[found.entity].union_ !=
                (key == StandardKeyword::Union))
                return ill_formed(type,
                                  "the class-key of an elaborated-type-"
                                  "specifier agrees in kind with the class",
                                  "dcl.type.elab");
            befriend(c, found.entity.value());
            return AnalysisResult::WellFormed;
        }
        /* [dcl.type.elab]/3: a class-key naming an enumeration does not
           agree with it (clang's "use of 'E' with tag type that does not
           match previous declaration"), one a using-declaration of the
           space binds too */
        if (x.kind == Entity::Kind::Enumeration &&
            (considered || found.found_in == space))
            return ill_formed(type,
                              "the class-key of an elaborated-type-specifier "
                              "agrees in kind with the class",
                              "dcl.type.elab");
        /* a name brought by a using-declaration or directive, an entity
           that is no class */
        if (!outside || local || tokens.files.behavior.microsoft_compatibility)
            return not_supported_because(
                n, "class.friend",
                "a friend class name bound to something other than a class it "
                "can befriend");
    }
    /* [ext.microsoft] an unqualified friend class's name is looked up
       outside the innermost enclosing namespace */
    if (tokens.files.behavior.microsoft_compatibility && !local &&
        !entity_table.find(space, name)) {
        /* [impl.msvc.friend] (clang's MS compatibility: the class is declared
           in the innermost enclosing namespace, visible there) */
        befriend(c, declare_class(scope_at(space), name,
                                  key == StandardKeyword::Union,
                                  first_token(type)));
        return AnalysisResult::WellFormed;
    }
    if (tokens.files.behavior.microsoft_compatibility)
        return not_supported_because(n, "class.friend",
                                     "a friend class with no prior declaration "
                                     "in scope under Microsoft compatibility");
    /* no prior declaration in the scope: the class of that name the scope
       declares later ([namespace.memdef]/3, /11: lookup does not find it
       until then) */
    befriend_by_name(c, scope_at(space), name);
    return AnalysisResult::WellFormed;
}

/* [ext.microsoft] whether scope's declaration of name is one a friend
   declaration of that name and type may redeclare under clang's MS
   compatibility: a function of the same type, or anything else of the name
   (an overload of another type is a new function) */
static bool microsoft_friend_redeclares(sema::Scope scope, uint32_t name,
                                        QualifiedType type)
{
    const SemanticAnalysis &analysis = sema::current_analysis();
    Optional<sema::Declared> first = scope.bound(name);
    if (!first)
        return false;
    if (analysis.entity_table[first.value()].kind != Entity::Kind::Function)
        return true;
    bool same_type = false;
    for (sema::Declared f : analysis.overloads_of(first))
        if (analysis.entity_table[f].type.unqualified() == type.unqualified())
            same_type = true;
    return same_type;
}

/* ---- a friend function: [class.friend]/4 to /8 --------------------------- */

/* [class.friend]/5: "When a friend declaration refers to an overloaded name
   or operator, only the function specified by the parameter types becomes a
   friend": the function of the overload set starting at first whose
   parameter-type-list is type's, 0 if none */
Optional<sema::Function>
SemanticAnalysis::overload_with_parameters(sema::Declared first,
                                           QualifiedType type) const
{
    for (sema::Declared o : overloads_of(first)) {
        if (entity_table[o].kind != Entity::Kind::Function)
            break;
        if (same_signature(function_of(o), type))
            return function_or_none(o);
    }
    return {};
}

sema::Function
SemanticAnalysis::last_overload(Optional<sema::Function> first_function,
                                Optional<sema::Scope> of_scope) const
{
    sema::Function first = first_function.value();
    for (;;) {
        Optional<sema::Declared> next =
            declared_or_none(entity_table[first].details().next_overload);
        if (!next)
            return first;
        if (of_scope && next.value().enclosing() != of_scope.value())
            return first;
        first = function_of(next.value());
    }
}

bool SemanticAnalysis::same_signature(sema::Function f,
                                      QualifiedType type) const
{
    return entity_table[f].kind == Entity::Kind::Function &&
           same_parameters(type_table, f.type().unqualified(),
                           type.unqualified());
}

Optional<sema::Function>
SemanticAnalysis::constructor_with_parameters(sema::Class c,
                                              QualifiedType type) const
{
    for (sema::Function ctor : c.constructors())
        if (same_signature(ctor, type))
            return function_or_none(ctor);
    return {};
}

Optional<sema::Function> SemanticAnalysis::function_beside_template(
    sema::Declared name, QualifiedType type,
    Optional<sema::Scope> scope_scope) const
{
    for (const TemplateNameFunction &x : template_name_functions)
        if (x.name == name && same_signature(x.function, type) &&
            (!scope_scope ||
             declaring_scope(x.function)
                 .in_inline_namespace_set_of(scope_scope.value())))
            return x.function;
    return {};
}

/* a function of block_declared whose name and parameter-type-list are
   these, in namespace scope, 0 if none: one declared by an earlier friend
   declaration or block-scope declaration, not bound in its namespace */
Optional<sema::Function>
SemanticAnalysis::declared_unbound(sema::Scope scope, uint32_t name,
                                   QualifiedType type) const
{
    for (sema::Declared e : block_declared) {
        const Entity &x = entity_table[e];
        if (x.enclosing == scope && x.name == name &&
            x.kind == Entity::Kind::Function &&
            same_parameters(type_table, x.type.unqualified(),
                            type.unqualified()))
            return function_of(e);
    }
    return {};
}

/*
 * A friend function declaration or definition in class c:
 *
 *   /8: "No storage-class-specifier shall appear in the decl-specifier-seq
 *   of a friend declaration."
 *   /6: "A function can be defined in a friend declaration of a class if
 *   and only if the class is a non-local class, the function name is
 *   unqualified, and the function has namespace scope."
 *   /4: "A function first declared in a friend declaration has the linkage
 *   of the namespace of which it is a member ...  Otherwise, the function
 *   retains its previous linkage."  [namespace.memdef]/3: it is a member of
 *   the innermost enclosing namespace, not found by ordinary lookup until
 *   declared there (argument-dependent lookup finds it,
 *   [basic.lookup.argdep]/4.3).
 *   /5: of an overload set, the function with these parameter types.
 *   /7: "Such a function is implicitly an inline function if it is
 *   attached to the global module.  A friend function defined in a class is
 *   in the (lexical) scope of the class in which it is defined": its body
 *   is analysed with the class's members (friend_function_body) after the
 *   class is complete, as a member function's (bodies).
 *   /11: in a local class, local_friend_function.
 *
 * The declarator chooses: a qualified name is a member of another class
 * (friend_member_function) or of a namespace (qualified_friend_function).
 */
AnalysisResult SemanticAnalysis::friend_function(sema::Class c, SyntaxRef n,
                                                 OwnedArray<SyntaxRef> &bodies)
{
    /* [ext:gnu_attributes] before it all: GCC's, which a friend's
       definition has no rules for beyond its form (visibility as the
       class's members') */
    uint32_t leading = leading_gnu_attributes(n);
    VTRY(attributes, refuse_unapplied_leading_attributes(n));
    /* [impl.clang]: its visibility is the function's, as of any later
       declaration (hidden before friend, libc++'s _LIBCPP_HIDE_FROM_ABI) */
    GnuAttributeSet leading_written;
    VTRY(a, leading_gnu_attribute_set(n, leading_written));
    SyntaxTail tail(n, leading);
    uint32_t count = n.size() - leading;
    bool defines = n.is(SyntaxKind::FunctionDefinition);
    Optional<sema::Scope> local = local_scope_of(c);
    /* a requires-clause between the declarator and the body (the
       trailing one of [dcl.decl]/1) */
    SyntaxElement requires_clause = {};
    if (defines && count == 4 && tail[2].is(SyntaxKind::RequiresClause))
        requires_clause = tail[2];
    if (defines) {
        auto body = n.function_definition().function_body();
        if ((count != 3 && !requires_clause) ||
            !tail[0].is(SyntaxKind::DeclSpecifierSeq) ||
            !body.is(SyntaxKind::FunctionBody, SyntaxKind::FunctionTryBlock))
            return not_supported_because(
                n, "class.friend",
                "a friend function definition of an unhandled form");
        if (!body.defaulted() && !body.plain())
            return not_supported_because(
                n, "dcl.fct.def.general",
                "a friend function body that is neither plain nor defaulted");
        /* /6: "if and only if the class is a non-local class" */
        if (local)
            return ill_formed(n,
                              "a function cannot be defined in a friend "
                              "declaration of a local class",
                              "class.friend");
    } else if (n.is(SyntaxKind::MemberDeclaration) && count == 4 &&
               tail[2].is(SyntaxKind::RequiresClause)) {
        /* [temp.friend]/9: "A non-template friend declaration with a
           requires-clause shall be a definition." (in a class that is not
           templated, [dcl.decl]/4 forbids the requires-clause too) */
        return ill_formed(tail[2],
                          "a non-template friend declaration with a "
                          "requires-clause shall be a definition",
                          "temp.friend");
    } else if (!n.is(SyntaxKind::MemberDeclaration) || count != 3 ||
               !tail[2].is(PreprocessingOpOrPunc::Semicolon)) {
        return not_supported_because(
            n, "class.friend",
            "a friend declaration with a declarator that is not a single "
            "declaration ended by a semicolon");
    } else if (tail[1].is(SyntaxKind::MemberDeclarator,
                          SyntaxKind::MemberDeclaratorList)) {
        /* [temp.friend]/9: "A non-template friend declaration with a
           requires-clause shall be a definition." (the other parts of a
           member-declarator, an initializer or a bit-field width, no
           friend function has either) */
        for (SyntaxElement x : tail[1].elements())
            if (x.is(SyntaxKind::RequiresClause))
                return ill_formed(x,
                                  "a non-template friend declaration with a "
                                  "requires-clause shall be a definition",
                                  "temp.friend");
        /* [class.friend]/3, [class.mem]: a friend function has no pure
           specifier, default member initializer or bit-field width */
        if (tail[1].is(SyntaxKind::MemberDeclarator) && tail[1].size() > 1)
            return ill_formed(tail[1],
                              "a friend declaration cannot have a "
                              "pure-specifier, an initializer or a bit-field "
                              "width",
                              "class.friend");
        return not_supported_because(
            n, "class.friend",
            "a friend declaration with a member-declarator list");
    }
    Specified s;
    /* [dcl.spec.auto]/3: a friend function's
       return type can be a placeholder */
    placeholder_allowed = true;
    AnalysisResult r = with_value(friend_allowed, true, [&] {
        return decl_specifier_seq(tail[0], s, false);
    });
    if (r != AnalysisResult::WellFormed)
        return r;
    bool defines_class = false;
    if (s.declares_class)
        for (SyntaxElement x : tail[0].elements())
            if (x.is(SyntaxKind::ClassSpecifier))
                defines_class = true;
    if (!s.friend_ || s.typedef_ || defines_class || s.declares_enumeration)
        return not_supported_because(
            n, "class.friend",
            "a friend function without friend, or with typedef or a class or "
            "enumeration definition");
    /* /8 */
    if (s.static_ || s.extern_ || s.mutable_ || s.c11_thread_local ||
        s.cxx_thread_local)
        return ill_formed(tail[0],
                          "no storage-class-specifier shall appear in the "
                          "decl-specifier-seq of a friend declaration",
                          "class.friend");
    /* [dcl.fct.spec]/2: "The virtual specifier shall be used only in the
       initial declaration of a non-static member function" (a friend is
       not a member, /1) */
    if (s.virtual_)
        return ill_formed(tail[0],
                          "virtual only in the declaration of a member "
                          "function",
                          "dcl.fct.spec");
    /* a constructor or destructor of another class (friend A::A();) has no
       type in its decl-specifier-seq */
    bool no_type = !s.has_type;
    QualifiedType type = s.type;
    if (no_type)
        type = QualifiedType::make(
            type_table.fundamental(FundamentalType::Void), cv_none);
    /* [temp.friend]/1, [temp.arg.explicit]: friend R f<>(P); names the
       specialization of the function template f the declared type picks
       (as an explicit instantiation declaration names it): it is the
       friend */
    SyntaxElement declared = DeclaratorParts::of_declaration(n).id;
    if (auto q = declared.qualified_id(); q && q.size() == 2)
        declared = first_element(q.elements(1));
    if (!defines && !no_type && declared.is(SyntaxKind::SimpleTemplateId))
        return friend_specialization(c, n, leading);
    DeclaratorMeaning m;
    function_cv = cv_none;
    function_ref = RefQualifier::None;
    function_parameters.clear();
    Optional<sema::Class> class_before = defining_class;
    friend_declarator = true;
    r = declarator(n, tail[1], type, m);
    friend_declarator = false;
    defining_class = class_before;
    if (r != AnalysisResult::WellFormed)
        return r;
    VTRY_SET(r, misplaced_function_qualifiers(n, type, false));
    /* /3: a friend declaration that does not declare a function is of a
       class (friend class X;, friend T;): one with a declarator of another
       type, friend int X::m;, is ill-formed ([impl.clang] "friends can
       only be classes or functions") */
    if (!no_type &&
        type_table[type.unqualified()].kind != Type::Kind::Function &&
        !depends_on_template_parameter(type))
        return ill_formed_at_token(n.first_token(),
                                   "a friend declaration with a declarator "
                                   "declares a function",
                                   "class.friend");
    /* /6: "the function name is unqualified" */
    if (defines && (!m.qualifier.is_global() || m.qualified_namespace))
        return ill_formed_at_token(m.id,
                                   "a function defined in a friend "
                                   "declaration has an unqualified name",
                                   "class.friend");
    /* [temp.friend]/1: a qualified name that only function templates
       declare names the specialization of one that the type picks */
    if (!defines && !no_type && m.has_id &&
        (!m.qualifier.is_global() || m.qualified_namespace)) {
        Optional<sema::Scope> in = optional_scope(m.qualifier);
        if (!in)
            in = m.namespace_qualifier;
        sema::Scope looked_in = global_scope();
        if (in)
            looked_in = in.value();
        Optional<sema::Declared> named =
            looked_in.bound(tokens.identifier(m.id));
        if (named && entity_table[named.value()].kind == Entity::Kind::None &&
            entity_table[named.value()].held_by_template) {
            /* (a non-template function of the type comes first, /1.2) */
            OwnedArray<sema::Function> functions;
            inline_set_functions(named.value(), functions);
            bool plain = false;
            for (sema::Function f : functions)
                if (f.type() == type)
                    plain = true;
            if (!plain)
                return friend_specialization(c, n, leading);
        }
    }
    if (m.qualified_namespace && m.qualifier.is_global()) {
        /* (an operator function names its operator as a plain function
           its name: LLVM's friend raw_ostream &llvm::operator<<) */
        if (!m.has_id ||
            (m.operator_function && m.allocation != AllocationFunction::None) ||
            m.destructor || m.conversion_function || m.literal_operator ||
            m.aligned || m.gnu_flags || function_qualified() || c_language ||
            type_table[type.unqualified()].kind != Type::Kind::Function)
            return not_supported_because(n, "class.friend",
                                         "a namespace-qualified friend that is "
                                         "not a plain named function");
        return qualified_friend_function(c, n, m, type);
    }
    if (!m.qualifier.is_global() && m.has_id)
        return friend_member_function(c, n, m, type, no_type, s.constexpr_);
    if (no_type)
        return not_supported_because(
            n, "class.friend",
            "an unqualified friend function declared without a type");
    /* an operator function ([over.oper]: its declaration's checks are
       operator_function_declaration's), not an allocation function */
    if (!m.has_id || !m.qualifier.is_global() || m.qualified_namespace ||
        m.literal_operator || m.destructor || m.aligned || m.gnu_flags ||
        function_qualified() ||
        type_table[type.unqualified()].kind != Type::Kind::Function)
        return not_supported_because(
            n, "class.friend",
            "a friend function that is not a plain named or operator function");
    /* [dcl.fct.default]/4: "If a friend declaration D specifies a default
       argument expression, that declaration shall be a definition and
       there shall be no other declaration of the function in the
       translation unit" ([impl.clang] the friend declared all the same) */
    bool default_argument = false;
    for (const ParameterMeaning &parameter : function_parameters)
        if (parameter.default_argument)
            default_argument = true;
    OwnedArray<ParameterMeaning> defaulted_parameters;
    if (default_argument)
        for (const ParameterMeaning &parameter : function_parameters)
            defaulted_parameters.append(parameter);
    /* (analysed once, counted once: a new-expression judges its
       candidates; a redeclaration is counted by its checks) */
    AnalysedAllocation counted(allocation_declarations_analysed,
                               m.allocation != AllocationFunction::None);
    /* [basic.stc.dynamic.allocation]/1: an allocation function is a class
       member or a function of the global scope */
    if (m.allocation != AllocationFunction::None) {
        if (!c.scope().innermost_namespace().is_global())
            return ill_formed_at_token(m.id,
                                       "an allocation function cannot be "
                                       "declared inside a namespace",
                                       "basic.stc.dynamic.allocation");
    }
    uint32_t name = tokens.identifier(m.id);
    if (defines && explicit_body(tail[count - 1], StandardKeyword::Default) &&
        comparison_operator_name(name)) {
        const char *misfit = defaulted_comparison_misfit(
            c, name, type, false, cv_none, RefQualifier::None);
        if (*misfit)
            return ill_formed(n, misfit, "class.compare.default");
    }
    if (defines && explicit_body(tail[count - 1], StandardKeyword::Default) &&
        !defaulted_equality_declared(c, name, type))
        return not_supported_because(
            n, "class.compare.default",
            "a defaulted friend that is no accepted defaulted comparison");
    /* [dcl.fct.default]/4: a local friend declaration is never a
       definition, so it has no default argument */
    if (local && default_argument)
        static_cast<void>(recovered_error_at(
            n.first_token(),
            "a friend declaration specifying a default argument shall be a "
            "definition",
            "dcl.fct.default"));
    if (local)
        return local_friend_function(c, n, m, type);
    if (requires_clause)
        return constrained_friend_function(c, n, m, type, s, requires_clause,
                                           bodies, defaulted_parameters);
    sema::Scope space = c.scope().innermost_namespace();
    /* [namespace.udecl]/14 conflicts a function declaration only with a
       using-declaration's non-template function of the same parameter-type-
       list: where using-declarations add function templates to a name the
       function templates of the namespace hold (LLVM's using
       BitmaskEnumDetail::operator<< beside Error's friend operator<<), the
       friend is the namespace's function as without them, unless a function
       of another namespace with its parameters is among the name's */
    bool using_bound = entity_table.bound_by_using(space, name);
    Optional<sema::Declared> prior = space.bound(name);
    bool templates_held =
        prior && entity_table[prior.value()].kind == Entity::Kind::None &&
        entity_table[prior.value()].held_by_template;
    bool conflicting = false;
    if (using_bound && templates_held) {
        OwnedArray<sema::Function> functions;
        inline_set_functions(prior.value(), functions);
        for (sema::Function f : functions)
            if (f.enclosing() != space && same_signature(f, type))
                conflicting = true;
    }
    /* [namespace.udecl]/14: a friend with the parameters of a function a
       using-declaration brought to the namespace conflicts with it */
    if (using_bound && !templates_held && !entity_table[space].unknown_names &&
        prior && entity_table[prior.value()].kind == Entity::Kind::Function) {
        Optional<sema::Function> same =
            overload_with_parameters(prior.value(), type);
        if (same && entity_table[same.value()].enclosing != space)
            return ill_formed_at_token(m.id,
                                       "a friend function conflicts with the "
                                       "target of a using-declaration",
                                       "namespace.udecl");
    }
    /* [class.compare.default]/1 (CWG2547): "A definition of a comparison
       operator as defaulted that appears in a class shall be the first
       declaration of that function" */
    if (defines && explicit_body(tail[count - 1], StandardKeyword::Default) &&
        comparison_operator_name(name) && prior &&
        entity_table[prior.value()].kind == Entity::Kind::Function &&
        overload_with_parameters(prior.value(), type))
        return ill_formed_at_token(m.id,
                                   "a definition of a comparison operator as "
                                   "defaulted that appears in a class shall "
                                   "be the first declaration of that function",
                                   "class.compare.default");
    /* [namespace.udecl]/14 (/10 in C++98): a function's declaration in
       the namespace whose name a using-declaration binds to a variable,
       enumerator or class there conflicts with it (clang's "cannot befriend
       target of using declaration") */
    if (using_bound && !entity_table[space].unknown_names && prior &&
        entity_table[prior.value()].enclosing != space &&
        (entity_table[prior.value()].kind == Entity::Kind::Variable ||
         entity_table[prior.value()].kind == Entity::Kind::Enumerator))
        return ill_formed_at_token(m.id,
                                   "a friend function conflicts with the "
                                   "target of a using-declaration",
                                   "namespace.udecl");
    if (entity_table[space].unknown_names ||
        (using_bound && (!templates_held || conflicting)))
        return not_supported_because(
            n, "class.friend",
            "a friend function in a namespace with unknown names or the name "
            "bound by a using-declaration");
    Optional<sema::Function> befriended;
    /* (templates of another namespace alone: none of the namespace's own
       functions to redeclare) */
    if (using_bound && prior && entity_table[prior.value()].enclosing != space)
        prior = {};
    if (prior) {
        if (entity_table[prior.value()].kind == Entity::Kind::None &&
            entity_table[prior.value()].held_by_template &&
            entity_table[prior.value()].enclosing == space) {
            /* [temp.over]/1: the name is held by a function template of
               the namespace; the non-template functions of the name are
               in template_name_functions (as a declaration finds them) */
            befriended = function_beside_template(prior.value(), type);
        } else if (entity_table[prior.value()].kind != Entity::Kind::Function) {
            /* [basic.scope.declarative]: a variable or typedef-name of the
               namespace and a function cannot share a name */
            if (entity_table[prior.value()].enclosing == space &&
                (entity_table[prior.value()].kind == Entity::Kind::Variable ||
                 entity_table[prior.value()].kind == Entity::Kind::TypedefName))
                return ill_formed_at_token(
                    m.id, "a friend function redeclares a non-function",
                    "basic.scope.scope");
            return not_supported_because(n, "class.friend",
                                         "a friend function whose name is "
                                         "already bound to a non-function");
        }
        if (!befriended)
            befriended = overload_with_parameters(prior.value(), type);
    }
    if (!befriended)
        befriended = declared_unbound(space, name, type);
    /* (or an earlier friend declaration gave default arguments) */
    bool defaulted_before = false;
    for (sema::Function f : friend_default_functions)
        if (befriended && f == befriended.value())
            defaulted_before = true;
    if (befriended && (default_argument || defaulted_before))
        static_cast<void>(recovered_error_at(
            n.first_token(),
            "a friend declaration specifying a default argument shall be the "
            "only declaration of the function",
            "dcl.fct.default"));
    else if (default_argument && !defines)
        static_cast<void>(recovered_error_at(
            n.first_token(),
            "a friend declaration specifying a default argument shall be a "
            "definition",
            "dcl.fct.default"));
    /* (its default arguments wait for the class to be complete,
       [class.mem]/6, and a later declaration of it is an error) */
    bool keeps_defaults = !befriended && default_argument && defines;
    if (befriended) {
        withdraw_friend_equality(c, befriended.value());
        /* /4: "Otherwise, the function retains its previous linkage";
           [over.load]/2, [dcl.link]: a return type or language linkage of
           its own is not analysed.  [dcl.link]/5: an extern "C" function
           declared again without a linkage-specification keeps its
           language linkage (a definition here is not analysed) */
        if (!(entity_table[befriended.value()].type == type) ||
            (entity_table[befriended.value()].c_language_linkage && defines) ||
            c_language)
            return not_supported_because(
                n, "class.friend",
                "a friend redeclaration with another type, or of an extern "
                "\"C\" function");
    } else {
        /* (within an unnamed namespace the function's linkage is internal
           whatever its type's) */
        bool no_linkage = type_without_external_linkage(type, true) &&
                          !scope_at(space).within_unnamed_namespace();
        /* (one defined here is defined whatever its type's linkage) */
        bool local_definition = no_linkage && defines;
        /* ([ext.microsoft] clang's MS compatibility makes the same first
           declaration of a name no enclosing scope declares) */
        bool microsoft_unjudged = false;
        if (tokens.files.behavior.microsoft_compatibility) {
            for (sema::Scope outer = declaring_scope(space); !outer.is_global();
                 outer = outer.parent())
                if (microsoft_friend_redeclares(outer, name, type))
                    microsoft_unjudged = true;
            if (!space.is_global() &&
                microsoft_friend_redeclares(global_scope(), name, type))
                microsoft_unjudged = true;
        }
        if ((no_linkage && !local_definition) || microsoft_unjudged)
            return not_supported_because(
                n, "class.friend",
                "a first declaration by friend with a type without linkage or "
                "under Microsoft compatibility");
        /* /4: first declared here, it has the linkage of its namespace */
        befriended = new_function(name, scope_at(space));
        Entity &made = entity_table[befriended.value()];
        made.type = type;
        entity_table.set(made, &EntityDetails::implemented, m.implemented);
        made.operator_function = m.operator_function;
        made.linkage_of_name = Entity::Linkage::External;
        /* [dcl.link]/4: in a linkage-specification (its class's), the
           function has its language linkage: C's */
        made.c_language_linkage = c_language;
        /* [basic.link]/4: within an unnamed namespace, internal */
        if (scope_at(space).within_unnamed_namespace())
            made.linkage_of_name = Entity::Linkage::Internal;
        block_declared.append(befriended.value());
    }
    apply_instantiation_visibility(declared_of(befriended.value()),
                                   (s.gnu_flags | leading_written.gnu_flags) &
                                       gnu_visibility_flags);
    VTRY(rf,
         befriend_function(c, n, befriended.value(), s, m, defines, bodies));
    if (keeps_defaults) {
        defer_default_arguments(befriended.value(), n, defaulted_parameters, c);
        friend_default_functions.append(befriended.value());
    }
    if (defines && explicit_body(tail[count - 1], StandardKeyword::Default)) {
        /* [except.spec]/9: a defaulted comparison's specification is
           implicit (deduced), so a later declaration may say noexcept */
        if (!entity_table[befriended.value()].exceptions.written)
            entity_table[befriended.value()].exceptions.allows =
                ExceptionSpecification::Allowance::Implicit;
        declare_friend_equality(c, n, befriended.value());
    }
    return AnalysisResult::WellFormed;
}

/*
 * A friend function definition with a requires-clause, friend R f(P)
 * requires E { ... }:
 *
 *   [dcl.decl]/4: "The optional requires-clause in an init-declarator or
 *   member-declarator shall be present only if the declarator declares a
 *   templated function": c is a templated entity, a class template's
 *   specialization or a class in one ([temp.pre]/8).
 *   [temp.friend]/9: "A non-template friend declaration with a
 *   requires-clause shall be a definition (friend_function checks a
 *   declaration) ... Such a constrained friend function ... declaration
 *   does not declare the same function ... as a declaration in any other
 *   scope": each specialization of the enclosing template declares a
 *   function of its own, never a redeclaration of a namespace's, found by
 *   argument-dependent lookup through c ([basic.lookup.argdep]/4.3).
 *   [over.match.viable]/3: one whose constraints are not satisfied is not
 *   viable: E is checked with c's template arguments (as a member
 *   function's, class-specifier.cpp), the function marked
 *   constraint_unsatisfied, and its body not analysed ([temp.inst]/11:
 *   not instantiated unless used, which it cannot be).
 */
AnalysisResult SemanticAnalysis::constrained_friend_function(
    sema::Class c, SyntaxRef n, const DeclaratorMeaning &m, QualifiedType type,
    const Specified &s, SyntaxElement requires_clause,
    OwnedArray<SyntaxRef> &bodies,
    const OwnedArray<ParameterMeaning> &defaulted)
{
    bool templated = false;
    for (sema::Scope k = c; !k.namespace_scope(); k = k.parent())
        if (entity_table[k].instantiation)
            templated = true;
    if (!templated)
        return ill_formed(requires_clause,
                          "a trailing requires-clause is present only if the "
                          "declarator declares a templated function",
                          "dcl.decl");
    if (requires_clause.size() != 2)
        return not_supported_because(n, "temp.constr",
                                     "a requires-clause of a friend that is "
                                     "not the keyword and one expression");
    bool satisfied = true;
    VTRY(r, constraint_satisfied(first_element(requires_clause.elements(1)),
                                 current_scope, lookup_horizon, satisfied));
    sema::Scope space = c.scope().innermost_namespace();
    const sema::FunctionDeclaration f =
        new_function(tokens.identifier(m.id), space);
    Entity &made = entity_table[f];
    f.declare_type(type);
    entity_table.set(made, &EntityDetails::implemented, m.implemented);
    made.operator_function = m.operator_function;
    f.declare_linkage(Entity::Linkage::External);
    if (space.within_unnamed_namespace())
        f.declare_linkage(Entity::Linkage::Internal);
    made.constraint_unsatisfied = !satisfied;
    block_declared.append(f);
    if (!satisfied) {
        /* declared, not defined: its body is not instantiated */
        entity_table.add_declaration(f, n);
        befriend(c, f);
        return AnalysisResult::WellFormed;
    }
    VTRY(befriended, befriend_function(c, n, f, s, m, true, bodies));
    if (!defaulted.empty()) {
        defer_default_arguments(f, n, defaulted, c);
        friend_default_functions.append(f);
    }
    return befriended;
}

/*
 * What every friend declaration of a non-member function f in class c
 * does once f is known: its definition (/6, /7), the specifiers that
 * accumulate over its declarations, the declaration itself, and the
 * friendship.
 */
AnalysisResult SemanticAnalysis::befriend_function(
    sema::Class c, SyntaxRef n, sema::Function f, const Specified &s,
    const DeclaratorMeaning &m, bool defines, OwnedArray<SyntaxRef> &bodies)
{
    if (defines) {
        /* [basic.def.odr]/1: one definition */
        /* [temp.inst]/1 with [basic.def.odr]/1: the same definition
           instantiated in another specialization of its class template
           (a signature that does not depend on the specialization) */
        if (f.defined() || defined_again_by_friend(f, n, c))
            return ill_formed(n,
                              "redefinition of a function defined in a "
                              "friend declaration",
                              "basic.def.odr");
        /* /7: "implicitly an inline function" (no modules: every function
           is attached to the global module) */
        entity_table[f].inline_ = true;
        bodies.append(n);
        friend_definitions.append(
            {.definition = n, .function = f, .granting = c});
    }
    /* [dcl.inline]: a function is inline once a declaration says so;
       [dcl.constexpr]/1: constexpr implies inline, and every declaration
       of the function must have it */
    if (s.inline_)
        entity_table[f].inline_ = true;
    if (entity_table[f].first_declaration) {
        VTRY(c1, constexpr_redeclaration(m.id, f, s.constexpr_));
    }
    if (s.constexpr_) {
        entity_table[f].inline_ = true;
        entity_table[f].constexpr_ = true;
        entity_table[f].immediate = s.consteval_;
    }
    if (m.operator_function) {
        VTRY(o, operator_function_declaration(n, f));
    }
    entity_table.add_declaration(f, n);
    befriend(c, f);
    return AnalysisResult::WellFormed;
}

/*
 * [class.friend]/11: "If a friend declaration appears in a local class and
 * the name specified is an unqualified name, a prior declaration is looked
 * up without considering scopes that are outside the innermost enclosing
 * non-class scope.  For a friend function declaration, if there is no
 * prior declaration, the program is ill-formed."  The prior declaration is
 * a block-scope function declaration (void b(); in the function), which
 * declares a function of the namespace ([basic.link]/7): that function is
 * the friend.  (Not a definition: /6 refused it.)
 */
AnalysisResult SemanticAnalysis::local_friend_function(
    sema::Class c, SyntaxRef n, const DeclaratorMeaning &m, QualifiedType type)
{
    uint32_t name = tokens.identifier(m.id);
    LookupResult found = lookup_unqualified(name, LookupFilter::Any);
    if (found.unknown || found.ambiguous)
        return not_supported_because(n, "class.friend",
                                     "a local friend function whose name "
                                     "lookup is unknown or ambiguous");
    Optional<sema::Function> befriended;
    if (found.entity && !found.found_in.namespace_scope() &&
        entity_table[found.entity].kind == Entity::Kind::Function)
        befriended = overload_with_parameters(found.entity.value(), type);
    if (!befriended)
        return ill_formed_at_token(m.id,
                                   "a friend function declared in a local "
                                   "class shall have a prior declaration in "
                                   "the innermost enclosing block",
                                   "class.friend");
    if (!(entity_table[befriended.value()].type == type))
        return not_supported_because(n, "class.friend",
                                     "a local friend function of another type "
                                     "than its prior declaration");
    entity_table.add_declaration(befriended.value(), n);
    befriend(c, declared_of(befriended.value()));
    return AnalysisResult::WellFormed;
}

/* what a member of class k whose type is function declares by its
   parameter-type-list ([class.copy.ctor]/1, /2, [class.copy.assign]/1): a
   copy (one parameter k&, const k&, volatile k& or const volatile k&), a
   move (k&& and its cv forms) or neither */
SemanticAnalysis::CopyKind
SemanticAnalysis::copy_parameter(sema::Class k, QualifiedType function) const
{
    const struct Type &f = type_table[function.unqualified()];
    if (f.kind != Type::Kind::Function || f.parameter_count != 1 || f.variadic)
        return CopyKind::None;
    QualifiedType p = type_table.parameters(function.unqualified())[0];
    const struct Type &r = type_table[p.unqualified()];
    if (r.kind != Type::Kind::LvalueReference &&
        r.kind != Type::Kind::RvalueReference)
        return CopyKind::None;
    const struct Type &object = type_table[r.operand.unqualified()];
    if (object.kind != Type::Kind::ClassType || object.entity != k)
        return CopyKind::None;
    if (r.kind == Type::Kind::RvalueReference)
        return CopyKind::Move;
    return CopyKind::Copy;
}

/*
 * [class.friend]/5's member of another class when it is a special member
 * function class k declares implicitly and analysis has not declared yet
 * (declared when a use needs it): whether k has the member the friend
 * declaration of type `type` names.  An implicitly-declared member is a
 * declared member ([dcl.meaning]/1 is met), public and inline
 * ([class.default.ctor]/1, [class.dtor]/2, [class.copy.ctor]/6, /8,
 * [class.copy.assign]/2, /4):
 *   ~K()                when K has no user-declared destructor (/4);
 *   K()                 when K has no user-declared constructor;
 *   K(const K&)         when K has no user-declared copy constructor;
 *   K(K&&), K& operator=(K&&)   when K has no user-declared copy
 *                       constructor, copy assignment operator, move
 *                       constructor, move assignment operator or
 *                       destructor;
 *   K& operator=(const K&)      when K has no user-declared copy
 *                       assignment operator.
 * (The parameter's cv-qualification, const K& or K&, follows the
 * subobjects' members: the const form is taken, as for every class
 * analysis declares one for.)
 */
bool SemanticAnalysis::implicitly_declares(sema::Class k, bool destructor,
                                           bool assignment, QualifiedType type)
{
    const Entity &x = entity_table[k];
    Optional<sema::Function> dtor = k.destructor();
    bool user_destructor = dtor && !entity_table[dtor].implicit;
    if (destructor)
        return !user_destructor &&
               !type_table[type.unqualified()].parameter_count;
    /* the implicit ones take no volatile reference */
    if (type_table[type.unqualified()].parameter_count) {
        const struct Type &p =
            type_table[type_table.parameters(type.unqualified())[0]
                           .unqualified()];
        if ((p.kind == Type::Kind::LvalueReference ||
             p.kind == Type::Kind::RvalueReference) &&
            p.operand.cv().has(cv_volatile))
            return false;
    }
    bool user_constructor = false, user_copy = false, user_move = false;
    for (sema::Function o : constructors_of(x)) {
        if (o.implicit())
            continue;
        user_constructor = true;
        CopyKind kind = copy_parameter(k, o.type());
        if (kind == CopyKind::Copy)
            user_copy = true;
        else if (kind == CopyKind::Move)
            user_move = true;
    }
    bool user_copy_assign = false, user_move_assign = false;
    uint32_t name = operator_name(PreprocessingOpOrPunc::Equal);
    Optional<sema::Declared> first = k.scope().bound(name);
    for (sema::Declared o : overloads_of(first)) {
        if (entity_table[o].kind != Entity::Kind::Function)
            break;
        if (entity_table[o].implicit)
            continue;
        CopyKind kind = copy_parameter(k, entity_table[o].type);
        if (kind == CopyKind::Copy)
            user_copy_assign = true;
        else if (kind == CopyKind::Move)
            user_move_assign = true;
    }
    if (first && entity_table[first.value()].kind != Entity::Kind::Function)
        return false;
    CopyKind kind = copy_parameter(k, type);
    bool any_user = user_copy || user_copy_assign || user_move ||
                    user_move_assign || user_destructor;
    if (assignment) {
        if (kind == CopyKind::Copy)
            return !user_copy_assign;
        if (kind == CopyKind::Move)
            return !any_user &&
                   tokens.files.behavior.has(LanguageFeature::RvalueReferences);
        return false;
    }
    if (!type_table[type.unqualified()].parameter_count)
        return !user_constructor;
    if (kind == CopyKind::Copy)
        return !user_copy;
    if (kind == CopyKind::Move)
        return !any_user &&
               tokens.files.behavior.has(LanguageFeature::RvalueReferences);
    return false;
}

/*
 * [temp.friend]/1, [temp.arg.explicit]: the friend is the specialization of
 * a function template that the declared type picks.
 */
AnalysisResult SemanticAnalysis::friend_specialization(sema::Class c,
                                                       SyntaxRef n,
                                                       uint32_t lead)
{
    uint32_t index = 0;
    Specified named;
    ScopedValue<bool> allowed(friend_allowed, true);
    /* [class.friend]/11, [namespace.memdef]/3: an unqualified name is not
       looked up in the class: its own member of the name is passed over */
    sema::Scope scope = current_scope;
    Optional<sema::Class> in_class = defining_class;
    SyntaxElement id = DeclaratorParts::of_declaration(n).id;
    SyntaxElement name;
    if (id.is(SyntaxKind::SimpleTemplateId))
        name = id.simple_template_id().template_name();
    /* (a member of the class named after it, an argument's or a
       parameter's type, is looked up there: then not passed over) */
    bool class_names = false;
    if (name)
        for (TokenIndex t = name.token() + 1; t < n.end_token(); t = t + 1)
            if (tokens[t].kind == TokenKind::Identifier &&
                entity_table.find(c, tokens.identifier(t)))
                class_names = true;
    if (name && !class_names &&
        entity_table.find(c, tokens.identifier(name.token()))) {
        scope = c.scope().innermost_namespace();
        in_class = {};
    }
    ScopedValue<sema::Scope> looked_in(current_scope, scope);
    ScopedValue<Optional<sema::Class>> past_class(defining_class, in_class);
    VTRY(r, named_specialization(n, n, lead, false, true, named, index, c));
    FriendRecord f;
    f.granting = c;
    f.befriended =
        declared_or_none(instantiations.at_index(index).specialization);
    friends.append(f);
    return AnalysisResult::WellFormed;
}

/* whether the conversion functions a friend may name are all known: k is
   a complete class with no base, whose own conversion functions are no
   templates (one of a base, or a template's specialization, is not
   looked for) */
bool SemanticAnalysis::friend_conversion_known(Optional<sema::Class> k) const
{
    if (!k || entity_table[k].kind != Entity::Kind::ClassType ||
        !entity_table[k].defined ||
        base_has_conversion_functions(k->to_class()))
        return false;
    bool templates = false;
    for (sema::Declared o :
         overloads_of(own_conversion_functions(k->to_class())))
        templates = templates || entity_table[o].kind != Entity::Kind::Function;
    return !templates;
}

/*
 * [class.friend]/5: "A member function of a class X can be a friend of a
 * class Y": friend R A::f(P); friend A::A(P); friend A::~A();
 * friend R A::operator@(P);  The declaration "shall refer to a previously
 * declared member of the class to which the qualifier refers"
 * ([dcl.meaning]/1), by name, parameter-type-list and cv-qualifiers
 * ([over.load]/2, [class.mfct.non.static]); an implicitly-declared special
 * member is one (implicitly_declares).  It is that member that is the
 * friend, so its body is in a friend of c.
 */
AnalysisResult SemanticAnalysis::friend_member_function(
    sema::Class c, SyntaxRef n, const DeclaratorMeaning &m, QualifiedType type,
    bool no_type, bool is_constexpr)
{
    const sema::Scope k = m.qualifier;
    uint32_t name = tokens.identifier(m.id);
    /* [expr.prim.lambda.closure]/2 ([impl.clang] "a member of a lambda
       should not be the target of a friend declaration"): a closure type's
       members are unspecified beyond what the standard names, and none
       is a friend's target */
    if (const Optional<sema::Class> closure = k.as_class();
        closure && closure->is_lambda())
        return closure_member_friend(n, c, *closure);
    if ((m.operator_function && m.allocation != AllocationFunction::None) ||
        m.literal_operator ||
        (m.conversion_function && !friend_conversion_known(k.as_class())) ||
        m.aligned || m.gnu_flags || c_language ||
        entity_table[k].kind != Entity::Kind::ClassType ||
        type_table[type.unqualified()].kind != Type::Kind::Function)
        return not_supported_because(
            n, "class.friend",
            "a friend member function of an unhandled form (such as a "
            "conversion function or allocation function)");
    const sema::Class k_class = k.to_class();
    Optional<sema::Function> befriended;
    bool special = (m.destructor || no_type) && !m.conversion_function;
    bool assignment =
        m.operator_function && m.implemented == PreprocessingOpOrPunc::Equal;
    if (m.conversion_function) {
        /* [class.conv.fct]/1: the conversion function of k to the same
           type ([over.load]/2: with the same cv-qualifiers), whose
           conversion-type-id is looked up in k too ([basic.lookup.unqual]
           /8) */
        SyntaxRef conversion = conversion_function_id_of(n);
        if (!conversion)
            return not_supported_because(
                n, "class.friend",
                "a friend conversion function of an unhandled form");
        QualifiedType to;
        VTRY(cr, qualified_conversion_type(n, conversion, to));
        for (sema::Declared o : overloads_of(own_conversion_functions(k_class)))
            if (entity_table[o].kind == Entity::Kind::Function &&
                signature(o).result() == to &&
                entity_table[o].has_qualifiers(function_cv, function_ref))
                befriended = function_of(o);
    } else if (special) {
        /* [impl.clang] not diagnosed where the class is known only by
           instantiating a template ("FIXME: We should diagnose this"):
           the friend grants nothing */
        if (m.destructor && name != entity_table[k].name && instantiation_depth)
            return AnalysisResult::WellFormed;
        if (m.destructor && name != entity_table[k].name)
            return ill_formed(n,
                              "the class name after ~ shall name the "
                              "enclosing class",
                              "class.dtor");
        if (name != entity_table[k].name || function_qualified())
            return not_supported_because(
                n, "class.friend",
                "a friend constructor or destructor with another name or with "
                "cv-qualifiers");
        if (m.destructor) {
            befriended = destructor_of(k_class);
        } else {
            /* a constructor: by its parameters (an exception specification
               is not part of the match, [except.spec]/5 checks it) */
            befriended = constructor_with_parameters(k_class, type);
        }
    } else {
        Optional<sema::Declared> first = k.bound(name);
        if (first && entity_table[first.value()].kind != Entity::Kind::Function)
            return not_supported_because(
                n, "class.friend",
                "a friend member name that is not a function in its class");
        for (sema::Declared o : overloads_of(first)) {
            if (entity_table[o].kind != Entity::Kind::Function)
                break;
            if (same_signature(function_of(o), type) &&
                entity_table[o].has_qualifiers(function_cv, function_ref))
                befriended = function_of(o);
        }
        /* [over.load]/2: "Function declarations that differ only in the
           return type ... cannot be overloaded": the member of these
           parameters with another return type is no match */
        if (befriended && !(signature(befriended.value()).result() ==
                            type_table[type.unqualified()].operand))
            return not_supported_because(
                n, "class.friend",
                "a friend member function whose return type differs from the "
                "member's");
    }
    if (!befriended && (special || assignment) && entity_table[k].defined &&
        implicitly_declares(k_class, m.destructor, assignment, type)) {
        /* the implicitly-declared member analysis has not declared yet: it
           is public, so the friendship changes no access.  This declaration
           must agree with the implicit one: [dcl.constexpr]/1 "If any
           declaration of a function or function template has a constexpr
           ... specifier, then all its declarations shall contain the same
           specifier"; [except.spec]/4 the same for a non-throwing exception
           specification.  Known for a class whose special members are all
           trivial ([class.default.ctor]/3, [class.copy.ctor]/12,
           [class.copy.assign]/10, [class.dtor]/9: constexpr when they
           would satisfy the constexpr rules of the edition; [except.spec]/8
           non-throwing): its constructors constexpr from C++11 (the
           default constructor of a class with a data member only from
           C++20, which drops the rule that every member be initialized),
           its assignment operators from C++14, its destructor from C++20;
           all non-throwing (part of the type from C++17). */
        StandardEdition edition = tokens.files.behavior.edition;
        /* [except.spec]: before C++11 the implicit member of a class with
           no base and no member of class type is throw(), which this
           declaration, written without it, shall repeat ([impl.clang] an
           error there) */
        OwnedArray<sema::Class> subobjects;
        subobject_classes(k_class, subobjects);
        if (edition < StandardEdition::Cplusplus11 && subobjects.empty() &&
            !m.exceptions.written) {
            /* (an error clang recovers from: the befriending class stays
               usable, and [impl.clang] an invalid friend declaration grants
               access to every use, as an unsupported one does
               (SemaAccess.cpp's MatchesFriend)) */
            entity_table[c].access_unchecked = true;
            /* (no recovery in a substitution: the error decides it) */
            if (!analysing || diagnostics.suppressed || substituting)
                return ill_formed_at_token(n.first_token(),
                                           "a friend declaration of an "
                                           "implicit member is missing its "
                                           "exception specification",
                                           "except.spec");
            return recovered_error_at(n.first_token(),
                                      "a friend declaration of an implicit "
                                      "member is missing its exception "
                                      "specification",
                                      "except.spec");
        }
        /* [class.copy.ctor]/13 (C++11): a class with no base and no data
           member has a constexpr, non-throwing implicit copy or move
           constructor whatever its other special members are */
        const bool bare_copy =
            !m.destructor && !assignment && subobjects.empty() &&
            !entity_table[k].member_count &&
            type_table[type.unqualified()].parameter_count == 1 &&
            edition >= StandardEdition::Cplusplus11;
        if (!bare_copy && !trivial_special_members(k_class)) {
            /* (before C++11 no constexpr and no exception specification
               of the type to agree with) */
            if (edition < StandardEdition::Cplusplus11 &&
                !entity_table[k].instantiation)
                return AnalysisResult::WellFormed;
            return not_supported_because(
                n, "class.friend",
                "a friend of an implicit special member in a class whose "
                "special members are not all trivial");
        }
        bool constructor = !m.destructor && !assignment;
        bool constexpr_implicit = false;
        if (m.destructor)
            constexpr_implicit = edition >= StandardEdition::Cplusplus20;
        else if (assignment)
            constexpr_implicit = edition >= StandardEdition::Cplusplus14;
        else
            constexpr_implicit =
                tokens.files.behavior.has(LanguageFeature::RvalueReferences);
        if (constructor && !type_table[type.unqualified()].parameter_count &&
            entity_table[k].member_count &&
            edition < StandardEdition::Cplusplus20)
            return ill_formed(
                n,
                "a friend of an implicit default constructor of a class with "
                "members before C++20",
                "class.friend");
        if (is_constexpr != constexpr_implicit)
            return ill_formed_at_token(
                m.id,
                "every declaration of a function has the constexpr "
                "specifier if one does (the implicit declaration of the "
                "special member)",
                "dcl.constexpr");
        bool non_throwing = type_table[type.unqualified()].non_throwing;
        if (edition >= StandardEdition::Cplusplus17 && !m.destructor &&
            !non_throwing)
            return ill_formed_at_token(
                m.id,
                "every declaration of a function has a non-throwing "
                "exception specification if one does (the implicit "
                "declaration of the special member)",
                "except.spec");
        return AnalysisResult::WellFormed;
    }
    if (!befriended)
        return ill_formed_at_token(m.id,
                                   "when the declarator-id is qualified, the "
                                   "declaration shall refer to a previously "
                                   "declared member of the class",
                                   "dcl.meaning");
    if (!entity_table[befriended.value()].implicit) {
        VTRY(cr,
             constexpr_redeclaration(m.id, befriended.value(), is_constexpr));
        entity_table.add_declaration(befriended.value(), n);
    }
    befriend(c, declared_of(befriended.value()));
    return AnalysisResult::WellFormed;
}

/*
 * [class.friend]/1, [dcl.meaning]/1: a friend function named by a qualified
 * name, friend R ns::f(P);: "the declaration shall refer to a previously
 * declared member of the ... namespace to which the qualifier refers" (of an
 * element of its inline namespace set); it is that function, with its
 * return type ([over.load]/2).  /6: it is not a definition.
 */
AnalysisResult SemanticAnalysis::qualified_friend_function(
    sema::Class c, SyntaxRef n, const DeclaratorMeaning &m, QualifiedType type)
{
    uint32_t name = tokens.identifier(m.id);
    sema::Scope scope = m.namespace_qualifier;
    LookupResult found = lookup_in_namespace(scope, name, LookupFilter::Any);
    /* [temp.over]/1: a name the namespace's function templates hold (LLVM's
       llvm::operator<< beside its templates): the friend is the
       namespace's non-template function of its type */
    Optional<sema::Declared> held = found.unknown_entity;
    if (found.unknown && !found.ambiguous && held &&
        entity_table[held.value()].kind == Entity::Kind::None &&
        entity_table[held.value()].held_by_template &&
        entity_table[held.value()].enclosing == scope) {
        OwnedArray<sema::Function> functions;
        inline_set_functions(held.value(), functions);
        for (sema::Function f : functions)
            if (f.enclosing() == scope && f.type() == type &&
                !entity_table[f].c_language_linkage) {
                entity_table.add_declaration(f, n);
                befriend(c, f);
                return AnalysisResult::WellFormed;
            }
    }
    if (found.ambiguous || found.unknown)
        return not_supported_because(n, "dcl.meaning",
                                     "a qualified friend whose namespace "
                                     "lookup is ambiguous or unknown");
    if (!found.entity)
        return ill_formed_at_token(m.id,
                                   "a qualified friend declaration shall "
                                   "refer to a previously declared member "
                                   "of the namespace",
                                   "dcl.meaning");
    sema::Declared prior = found.entity.value();
    sema::Scope in = prior.enclosing();
    /* [dcl.link]/7: the extern "C" functions of one name in two
       namespaces are one function, whichever declared it first */
    if (entity_table[prior].kind == Entity::Kind::Function &&
        entity_table[prior].c_language_linkage && found.found_in == scope &&
        in != scope && scope.bound(name) == found.entity &&
        /* (a using-declaration's target is not befriended) */
        !entity_table.bound_by_using(scope, name) &&
        entity_table[prior].type == type) {
        /* [dcl.fct.default]/4, as below */
        for (const ParameterMeaning &parameter : function_parameters)
            if (parameter.default_argument)
                return ill_formed(n,
                                  "a friend declaration specifying a default "
                                  "argument shall be the only declaration",
                                  "dcl.fct.default");
        befriend(c, prior);
        return AnalysisResult::WellFormed;
    }
    /* [impl.clang] a function the namespace has only by a
       using-declaration (the qualified name's lookup finds its target,
       [namespace.udecl]/1): clang does not befriend it, "cannot befriend
       target of using declaration" (cwg386; [dcl.meaning]/2.2 would) */
    if (entity_table[prior].kind == Entity::Kind::Function &&
        found.found_in == scope && in != scope &&
        entity_table.bound_by_using(scope, name) &&
        !entity_table[prior].c_language_linkage)
        return ill_formed_at_token(m.id,
                                   "a friend declaration names the target of "
                                   "a using-declaration",
                                   "namespace.udecl");
    if (entity_table[prior].kind != Entity::Kind::Function ||
        found.found_in.bound(name) != found.entity || found.found_in != in)
        /* a template, or named by a using-declaration or directive */
        return not_supported_because(
            n, "class.friend",
            "a qualified friend naming a non-function, such as a template or a "
            "name brought by using");
    for (sema::Scope y = scope_at(in); y != scope; y = y.parent())
        if (y.is_global() || !entity_table[y].inline_)
            return not_supported_because(n, "dcl.meaning",
                                         "a qualified friend naming a member "
                                         "of a non-inline nested namespace");
    Optional<sema::Function> befriended = overload_with_parameters(prior, type);
    if (!befriended)
        return ill_formed_at_token(m.id,
                                   "a qualified friend declaration shall "
                                   "refer to a previously declared member "
                                   "of the namespace",
                                   "dcl.meaning");
    if (!(entity_table[befriended.value()].type == type))
        return not_supported_because(
            n, "class.friend",
            "a qualified friend of another type than the function");
    /* [dcl.fct.default]/4: it was declared before */
    for (const ParameterMeaning &parameter : function_parameters)
        if (parameter.default_argument)
            return ill_formed(n,
                              "a friend declaration specifying a default "
                              "argument shall be the only declaration",
                              "dcl.fct.default");
    entity_table.add_declaration(befriended.value(), n);
    befriend(c, befriended.value());
    return AnalysisResult::WellFormed;
}

/* ---- a function defined in a friend declaration: [class.friend]/6, /7 ---- */

/* the scope unqualified lookup goes to after s: its enclosing one, or for
   a friend function defined in a class, the class (/7: "in the (lexical)
   scope of the class in which it is defined") */
sema::Scope SemanticAnalysis::lexical_parent(sema::Declared s) const
{
    if (entity_table[s].kind == Entity::Kind::Function &&
        entity_table[s].inline_) {
        /* (by the index: a scan of every friend definition here was 5%
           of a V8 TU's analysis) */
        friends_by_function.update(
            friend_definitions,
            [](const SemanticAnalysis::FriendDefinition &d) {
                return d.function.index();
            });
        /* (withdraw_friend_equality clears a record the chain keeps) */
        for (uint32_t i = friends_by_function.first(s.index()); i;
             i = friends_by_function.after(i))
            if (friend_definitions[i - 1].function.index() == s)
                return friend_definitions[i - 1].granting;
    }
    if (entity_table[s].kind == Entity::Kind::Function &&
        entity_table[s].c_language_linkage)
        for (size_t i = 0; i + 1 < c_linkage_definition_scopes.size(); i += 2)
            if (c_linkage_definition_scopes[i] == s)
                return scope_at(c_linkage_definition_scopes[i + 1]);
    return s.enclosing();
}

bool SemanticAnalysis::defined_again_by_friend(sema::Function f, SyntaxRef n,
                                               sema::Class c) const
{
    friends_by_function.update(friend_definitions,
                               [](const SemanticAnalysis::FriendDefinition &d) {
                                   return d.function.index();
                               });
    for (uint32_t i = friends_by_function.first(f.index()); i;
         i = friends_by_function.after(i)) {
        const SemanticAnalysis::FriendDefinition &d = friend_definitions[i - 1];
        if (d.function == f && d.definition == n && d.granting != c)
            return true;
    }
    return false;
}

bool sema::Function::defined_by_friend() const
{
    const SemanticAnalysis &analysis = current_analysis();
    analysis.friends_by_function.update(
        analysis.friend_definitions,
        [](const SemanticAnalysis::FriendDefinition &d) {
            return d.function.index();
        });
    return analysis.friends_by_function.first(id) != 0;
}

/* the function a friend definition n in class c defines (a class
   template's defines one per specialization, [temp.friend]), 0 if n is
   not one */
Optional<sema::Function>
SemanticAnalysis::friend_defined_by(SyntaxRef n, sema::Class c) const
{
    for (const SemanticAnalysis::FriendDefinition &d : friend_definitions)
        if (d.definition == n && d.granting == c)
            return function_or_none(d.function);
    return {};
}

/*
 * [class.compare.default]/5: the == a friend <=> of class c declared
 * implicitly is not declared when the member-specification declares one
 * explicitly, here a friend after that <=>: f, found as that
 * declaration's prior one, is then only what this declaration says.
 */
void SemanticAnalysis::withdraw_friend_equality(sema::Class c, sema::Function f)
{
    if (!f.implicit() || entity_table[f].details().implemented !=
                             PreprocessingOpOrPunc::EqualEqual)
        return;
    for (FriendDefinition &d : friend_definitions)
        if (d.granting == c && d.function == f) {
            d = {};
            Entity &made = entity_table[f];
            made.implicit = false;
            made.defined = false;
            made.inline_ = false;
            made.constexpr_ = false;
        }
}

/*
 * [class.compare.default]/5: "If the class definition does not explicitly
 * declare an == operator function, but declares a defaulted three-way
 * comparison operator function, an == operator function is declared
 * implicitly with the same access as the three-way comparison operator
 * function"; a friend <=> declares a friend == of the same parameters, found
 * by argument-dependent lookup ([basic.lookup.argdep]/4.3), defaulted as
 * the <=> is.  The member form is in class-specifier.cpp.
 */
Optional<sema::Function>
SemanticAnalysis::declare_friend_equality(sema::Class c, SyntaxRef definition,
                                          sema::Function f)
{
    if (entity_table[f].details().implemented !=
        PreprocessingOpOrPunc::Spaceship)
        return {};
    /* (declared with the friend declaration, in the complete-class context
       of the outermost class too) */
    for (const SemanticAnalysis::FriendDefinition &d : friend_definitions)
        if (d.definition == definition && d.granting == c && d.function != f)
            return function_or_none(d.function);
    uint32_t eq_name = operator_name(PreprocessingOpOrPunc::EqualEqual);
    /* "If the class definition does not explicitly declare an == operator
       function": a member of any parameters, or a friend, is one */
    if (entity_table.find(c, eq_name))
        return {};
    for (const FriendRecord &fr : friends)
        if (fr.granting == c && fr.befriended &&
            entity_table[fr.befriended].kind == Entity::Kind::Function &&
            entity_table[fr.befriended].name == eq_name)
            return {};
    sema::Scope space = c.scope().innermost_namespace();
    TypeIndex fn_t = f.type().unqualified();
    const struct Type &ft = type_table[fn_t];
    OwnedArray<QualifiedType> params;
    for (uint32_t i = 0; i < ft.parameter_count; i++)
        params.append(type_table.parameters(fn_t)[i]);
    QualifiedType eq_type = QualifiedType::make(
        type_table.function(
            QualifiedType::make(type_table.fundamental(FundamentalType::Bool),
                                cv_none),
            {params.data(), params.size()}, false),
        cv_none);
    /* a == of these parameters the program declares is the one used */
    if (Optional<sema::Declared> prior = space.bound(eq_name))
        if (entity_table[prior.value()].kind == Entity::Kind::Function &&
            overload_with_parameters(prior.value(), eq_type))
            return {};
    const sema::FunctionDeclaration eq = new_function(eq_name, space);
    Entity &made = entity_table[eq];
    eq.declare_type(eq_type);
    eq.define_implicitly();
    made.constexpr_ = f.constexpr_function();
    made.constexpr_implicit = entity_table[f].constexpr_implicit;
    eq.declare_operator(PreprocessingOpOrPunc::EqualEqual);
    eq.declare_exceptions(entity_table[f].exceptions);
    eq.declare_linkage(Entity::Linkage::External);
    if (space.within_unnamed_namespace())
        eq.declare_linkage(Entity::Linkage::Internal);
    block_declared.append(eq);
    befriend(c, eq);
    /* (defined by the friend declaration, which lowering emits) */
    friend_definitions.append(
        {.definition = definition, .function = eq, .granting = c});
    return function_or_none(eq);
}

/* its body, with the <=>'s */
AnalysisResult
SemanticAnalysis::implicit_friend_equality(sema::Class c,
                                           FunctionDefinition definition,
                                           SyntaxElement body, sema::Function f)
{
    Optional<sema::Function> eq = declare_friend_equality(c, definition, f);
    if (!eq)
        return AnalysisResult::WellFormed;
    last_declared = eq.value();
    return analyse_function_body(definition, body);
}

/* /7: the body of a friend defined in class c, in the class's scope: its
   declarator again for the parameters, then the body */
AnalysisResult SemanticAnalysis::friend_function_body(
    sema::Class c, FunctionDefinition definition, sema::Function f)
{
    current_declaration = definition;
    ScopedValue in_class(current_scope, c);
    const Optional<sema::Class> around = defining_class;
    ScopedValue<Optional<sema::Class>> grant_class(defining_class, c);
    Specified s;
    placeholder_allowed = true;
    AnalysisResult r = with_value(friend_allowed, true, [&] {
        return decl_specifier_seq(definition.decl_specifier_seq(), s, false);
    });
    QualifiedType type = s.type;
    DeclaratorMeaning m;
    if (r == AnalysisResult::WellFormed) {
        function_cv = cv_none;
        function_ref = RefQualifier::None;
        function_parameters.clear();
        r = declarator(definition, definition.declarator(), type, m);
        if (r == AnalysisResult::WellFormed)
            r = misplaced_function_qualifiers(definition, type, false);
    }
    if (r == AnalysisResult::WellFormed) {
        last_declared = f;
        auto body = definition.function_body();
        if (body.defaulted()) {
            ScopedValue<Optional<sema::Class>> compared(defaulted_comparison,
                                                        c);
            r = analyse_function_body(definition, body);
            if (f.name() == operator_name(PreprocessingOpOrPunc::EqualEqual))
                note_defaulted_equality(c, f);
            /* [class.spaceship]/3's implicit friend operator== */
            if (f.name() == operator_name(PreprocessingOpOrPunc::Spaceship))
                note_defaulted_equality(c, f);
            if (r == AnalysisResult::WellFormed)
                r = implicit_friend_equality(c, definition, body, f);
        } else {
            /* [class.friend]/6: the body is in the lexical scope of the
               class, but what it declares is the function's ([class.local]) */
            defining_class = around;
            ScopedValue in_body(access_class, c.scope());
            r = analyse_any_function_body(definition, body);
        }
    }
    return r;
}

} // namespace cplusplus
