/*
 * class-specifier.cpp: [class.pre] Classes: the analysis of a class-specifier
 * and of an elaborated-type-specifier that names a class (the grammar is
 * declaration/decl-specifier.cpp's, elaborated_or_class_specifier).
 *
 *     class-specifier:
 *         class-head { member-specification_opt }
 *
 *     class-head:
 *         class-key attribute-specifier-seq_opt class-head-name class-virt-specifier_opt base-clause_opt
 *         class-key attribute-specifier-seq_opt base-clause_opt
 *
 * What analysis has rules for so far (doc/PLAN-cxx-sema.md S4): a class
 * or struct whose members are non-static data members of complete object
 * types, static data members, member functions (static or not, defined in
 * the class or outside it), nested classes and enumerations.  A local or
 * nested class has data members only.  Bit-fields, unions, virtual
 * functions and member functions of local and nested classes are
 * `unsupported` with their subclause.  The layout is the Itanium ABI's,
 * made at the closing } (abi/itanium/layout.cpp).
 */
#include <algorithm>
#include "common/keep-extremum.h"
#include <bit>
#include "common/attributes.h"
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/class.h"

namespace cplusplus
{

ElaboratedParts::ElaboratedParts(SyntaxRef specifier, SyntaxElement passed_over)
{
    bool key_seen = false;
    for (SyntaxElement part : specifier.elements()) {
        if (!key_seen) {
            key_seen = true;
            continue;
        }
        if (passed_over && part == passed_over)
            continue;
        count++;
        if (part.nested_name_specifier() && count == 1)
            qualifier = part;
        else if (part.is(SyntaxKind::SimpleTemplateId))
            template_id = part;
        else if (part.is_identifier())
            identifier = part;
        else if (part.is(StandardKeyword::Template))
            template_keyword = part;
        else
            others++;
    }
}

/* [dcl.decl]/4: whether the member-declarator d of the declaration has a
   trailing requires-clause: a function-definition's, or the one behind a
   declarator of a member-declaration */
static SyntaxRef trailing_requires_clause(SyntaxElement declaration,
                                          SyntaxElement d)
{
    if (declaration.is(SyntaxKind::FunctionDefinition)) {
        return declaration.function_definition().requires_clause();
    }
    bool after = false;
    for (SyntaxElement part : declaration.elements())
        for (SyntaxElement item :
             part.items(SyntaxKind::MemberDeclaratorList)) {
            if (after && item.is(SyntaxKind::RequiresClause))
                return item;
            if (after)
                return {};
            after = !item.is_token() && item.index() == d.index();
        }
    return {};
}

static bool has_trailing_requires(SyntaxElement declaration, SyntaxElement d)
{
    return static_cast<bool>(trailing_requires_clause(declaration, d));
}

/* whether c is a class within a block scope, directly or as a class
   nested in such a class ([class.local]: its members have <local-name>
   symbols); not a class of namespace scope or nested in one */
bool SemanticAnalysis::names_local_class(SyntaxRef qualifier)
{
    auto q = nested_name_specifier(qualifier);
    return q.result() == AnalysisResult::WellFormed &&
           !is_namespace(declared_or_none(q.value().entity)) &&
           is_local_class(declared_of(q.value().entity));
}

void SemanticAnalysis::abandon(sema::Class c)
{
    entity_table[c].kind = Entity::Kind::None;
    note_held(c);
    entity_table.set(entity_table[c], &EntityDetails::size, 0);
}

bool SemanticAnalysis::is_local_class(sema::Declared c) const
{
    for (sema::Scope s = declaring_scope(c); !s.is_global(); s = s.parent())
        if (!s.namespace_scope() &&
            entity_table[s].kind != Entity::Kind::ClassType)
            return true;
    return false;
}

/*
 * [class.pre]/1: "A class is a type.  Its name becomes a class-name
 * ([class.name]) within its scope."  [class.name]/2: "A class declaration
 * introduces the class name into the scope where it is declared".
 */
AnalysisResult SemanticAnalysis::class_specifier(ClassSpecifier n,
                                                 TypeIndex &type)
{
    class_kept_ill_formed = false;
    AnalysisResult r = class_definition(n, type);
    bool kept = class_kept_ill_formed;
    class_kept_ill_formed = false;
    auto head = n.class_specifier().class_head();
    if (r == AnalysisResult::WellFormed || !head || kept)
        return r;
    /* a class whose definition is not analysed: its name is held in the
       scope it would be declared in, so that a later
       elaborated-type-specifier or class-name does not find (or declare)
       another class */
    sema::Scope held_in = scope_at(current_scope);
    if (defining_class)
        held_in = scope_of(defining_class);
    for (auto c : head.elements(1)) {
        if (!c.is_identifier())
            continue;
        uint32_t name = tokens.identifier(c.token());
        Optional<sema::Declared> e = held_in.bound(name);
        if (!e) {
            const sema::DeclaredDeclaration made = new_held_name(name, held_in);
            made.bind_in(held_in);
            note_held(made);
        } else if (Optional<sema::Class> declared = as_class(e->index());
                   declared && !declared->complete()) {
            /* (a complete class, a second definition of which is the
               error, stays the class it is: others derive from it) */
            entity_table[*e].kind = Entity::Kind::None;
            note_held(*e);
        }
        break;
    }
    return r;
}

/* whether a decl-specifier-seq has a class-specifier of an unnamed
   class */
bool SemanticAnalysis::declares_unnamed_class(SyntaxRef seq) const
{
    for (auto c : seq.elements()) {
        auto head = c.class_specifier().class_head();
        if (head && head.size() == 1)
            return true;
        /* (GNU attributes after the class-key: struct __attribute__((packed))
           { ... };) */
        if (head && head.size() == 2)
            for (SyntaxElement part : head.elements(1))
                if (part.is(SyntaxKind::GnuAttributeSpecifier))
                    return true;
    }
    return false;
}

/* the children of a member-declaration or function-definition from its
   declarator (at `from`) on */
MemberTail SemanticAnalysis::member_tail(SyntaxRef node, uint32_t from) const
{
    MemberTail t;
    for (SyntaxElement part : node.elements(from)) {
        if (!t.declarator) {
            t.declarator = part;
            continue;
        }
        if (!t.after && virt_specifier(part, t.override_, t.final_)) {
            t.virt_count++;
            continue;
        }
        if (!t.after)
            t.next = part;
        t.last = part;
        t.after++;
    }
    return t;
}

/*
 * [class.union.anon]/1: "A union of the form union { member-specification
 * } ; is called an anonymous union; it defines an unnamed type and an
 * unnamed object of that type called an anonymous union member if it is a
 * non-static data member or an anonymous union variable otherwise.  Each
 * member-declaration in the member-specification of an anonymous union
 * shall either define a non-static data member or be a
 * static_assert-declaration. ... The names of the members of an anonymous
 * union are bound in the scope inherited from the scope of the anonymous
 * union declaration."  An unnamed struct so is clang's extension, the same
 * with the struct's layout.  The member object takes a field of c like a
 * named one; a name of a member is bound in c to the member, whose class
 * says which object it is in (entity::anonymous_object).
 */
AnalysisResult SemanticAnalysis::anonymous_union_member(sema::Scope c,
                                                        SyntaxRef n,
                                                        const Specified &s,
                                                        Access access)
{
    /* [ext:clang_atomic] _Atomic on an anonymous union or struct is
       ignored with clang's warning "anonymous union cannot be '_Atomic'" */
    {
        const struct Type &atomic = type_table[s.type.unqualified()];
        if (atomic.kind == Type::Kind::Atomic &&
            type_table[atomic.operand.unqualified()].kind ==
                Type::Kind::ClassType) {
            Specified plain = s;
            plain.type =
                QualifiedType::make(atomic.operand.unqualified(), s.type.cv());
            return anonymous_union_member(c, n, plain, access);
        }
    }
    const struct Type record = type_table[s.type.unqualified()];
    /* [class.union.anon]/3: an anonymous union declared in a namespace
       shall be declared static (or be in an unnamed namespace, not
       analysed): a variable of internal linkage, its members names of the
       namespace */
    bool in_namespace = is_namespace(declared_or_none(c));
    /* [class.union.anon]/1: at block scope an anonymous union variable of
       automatic storage duration */
    bool in_block = entity_table[c].kind == Entity::Kind::BlockScope;
    /* (clang's unnamed struct is only for a class member: one in a
       namespace or a block is its error, [impl.clang]) */
    if ((in_block || in_namespace) && record.kind == Type::Kind::ClassType &&
        !entity_table[record.entity].union_)
        return ill_formed(n,
                          "an anonymous struct or class shall be a class "
                          "member",
                          "class.union.anon");
    if (in_namespace && !s.static_ && !scope_at(c).within_unnamed_namespace())
        return ill_formed(n,
                          "an anonymous union declared in a namespace shall "
                          "be declared static",
                          "class.union.anon");
    /* [class.union.anon]/3: "A storage class is not allowed in a
       declaration of an anonymous union in a class scope" */
    if (!in_namespace && !in_block && (s.static_ || s.extern_ || s.mutable_) &&
        record.kind == Type::Kind::ClassType &&
        entity_table[record.entity].union_)
        return ill_formed(n,
                          "an anonymous union in a class scope shall have no "
                          "storage class",
                          "class.union.anon");
    /* [impl.clang] a member struct of no members with a storage class or
       cv-qualifier "does not declare anything" (-Wmissing-declarations),
       yet is a member as one without them: the specifiers ignored */
    if (!in_namespace && !in_block && !s.typedef_ && !s.inline_ &&
        !s.constexpr_ &&
        (s.static_ || s.extern_ || s.mutable_ || s.type.cv()) &&
        record.kind == Type::Kind::ClassType &&
        !entity_table[record.entity].union_ &&
        !entity_table[record.entity].member_count) {
        Specified plain = s;
        plain.static_ = plain.extern_ = plain.mutable_ = false;
        plain.type = QualifiedType::make(s.type.unqualified(), cv_none);
        return anonymous_union_member(c, n, plain, access);
    }
    if (s.typedef_ || (s.static_ && !in_namespace) || s.extern_ || s.mutable_ ||
        s.inline_ || s.constexpr_ || s.type.cv().without(cv_const) ||
        s.aligned || s.gnu_flags.without(GnuFlag::DefaultVisibility) ||
        record.kind != Type::Kind::ClassType)
        return not_supported_because(
            n, "class.union.anon",
            "an anonymous union with a storage class, specifier, cv-qualifier "
            "or attribute, or not of class type");
    const sema::Class u = class_of(s.type);
    const Entity &x = entity_table[u];
    /* (one of size 0, a union of only a [ext:gnu_zero_length_array]
       flexible array member, is laid out: its alignment is known) */
    if (x.details().base_count ||
        (!size_of_type(s.type) && !alignment_of_type(s.type)))
        return not_supported_because(
            n, "class.union.anon",
            "an anonymous union with a base class or no size");
    if (in_block && (!u.is_union() || !u.trivial()))
        return not_supported_because(n, "class.union.anon",
                                     "a block-scope anonymous struct or "
                                     "union with a non-trivial member");
    for (sema::Declared f : declared_after(u)) {
        const Entity &member = entity_table[f];
        if (member.enclosing == u && member.kind == Entity::Kind::Variable &&
            !member.nonstatic_member)
            /* [class.union.anon]/1: "Each member-declaration in the
               member-specification of an anonymous union shall either
               define a non-static data member or be a
               static_assert-declaration" */
            return ill_formed(n,
                              "static data member not allowed in anonymous "
                              "union",
                              "class.union.anon");
    }
    /* [impl.clang] an anonymous union variable of a namespace has the
       symbol of its first named member (_ZL1i, _ZN12_GLOBAL__N_11lE): the
       entity carries that name, unbound in the namespace */
    uint32_t symbol_name = 0;
    if (in_namespace) {
        for (sema::Field member : u.members()) {
            symbol_name = member.name();
            if (symbol_name)
                break;
        }
    }
    const sema::VariableDeclaration e = new_variable(symbol_name, scope_at(c));
    /* [impl.defects] const union { ... }; as a member: the members are
       taken as not const, so that only a program assigning one, ill-formed,
       is told apart (and an overload on a non-const reference to one) */
    e.declare_type(QualifiedType::make(s.type.unqualified(), cv_none));
    if (in_namespace) {
        e.define();
        e.declare_linkage(Entity::Linkage::Internal);
        entity_table.add_declaration(e, n);
        entity_table.set(entity_table[u], &EntityDetails::anonymous_object, e);
        /* the variable is defined here, zero-initialized
           ([basic.stc.static]/2) */
        declare_name(n, e, n.first_token(), e.type(), false);
        return bind_anonymous_members(c, n, u);
    }
    if (in_block) {
        e.define();
        e.declare_automatic();
        entity_table.set(entity_table[u], &EntityDetails::anonymous_object, e);
        block_variables.append(e);
        return bind_anonymous_members(c, n, u);
    }
    e.declare_nonstatic_member();
    e.define();
    e.declare_field_number(entity_table[c].member_count);
    e.declare_linkage(entity_table[c].linkage_of_name);
    e.declare_access(access);
    entity_table.add_declaration(e, n);
    /* (a class analysed since added its members after c's) */
    make_members_contiguous(c.to_class());
    class_members.append(field_of(e));
    entity_table[c].member_count++;
    entity_table.set(entity_table[u], &EntityDetails::anonymous_object, e);
    if (!u.is_union()) {
        VTRY(struct_members, cxx03_union_members(u, n));
    }
    if (entity_table[c].union_ && variant_initialized(field_of(e))) {
        /* [class.union]/2: a variant member of an anonymous union within
           the union counts among its variant members */
        const sema::Class held_class = c.to_class();
        for (sema::Field member : held_class.members())
            if (member != e && variant_initialized(field_of(member)))
                return ill_formed(n, "initializing multiple members of union",
                                  "class.union");
    }
    return bind_anonymous_members(c, n, u);
}

/* whether a default member initializer of class c names, unqualified, a
   name lookup does not find yet: one an enclosing class declares later
   ([class.mem]/6) */
bool SemanticAnalysis::default_initializer_names_later_member(
    sema::Class c) const
{
    for (sema::Field member_index : c.members()) {
        SyntaxRef init =
            entity_table[member_index].details().default_initializer;
        if (!init)
            continue;
        for (TokenIndex t = init.first_token(); t < init.end_token(); t++) {
            if (tokens[t].kind != TokenKind::Identifier)
                continue;
            if (t > init.first_token()) {
                const Token &before = tokens[t - 1];
                if (before.kind == TokenKind::OperatorOrPunctuator &&
                    (is_operator(before, PreprocessingOpOrPunc::Dot) ||
                     is_operator(before, PreprocessingOpOrPunc::Arrow) ||
                     is_operator(before, PreprocessingOpOrPunc::ColonColon)))
                    continue;
            }
            LookupResult found =
                lookup_unqualified(tokens.identifier(t), LookupFilter::Any);
            if (!found.entity && !found.unknown && !found.ambiguous)
                return true;
        }
    }
    return false;
}

/* whether member m has a default member initializer, or is an anonymous
   union's (or struct's) object holding a member that has one */
bool SemanticAnalysis::variant_initialized(sema::Field m) const
{
    if (entity_table[m].details().default_initializer)
        return true;
    const struct Type &t = type_table[m.type().unqualified()];
    if (t.kind != Type::Kind::ClassType ||
        entity_table[t.entity].details().anonymous_object != m)
        return false;
    const sema::Class walked_class = class_of(t.entity);
    for (sema::Field member : walked_class.members())
        if (variant_initialized(member))
            return true;
    return false;
}

/* the names of the members of anonymous union u, and of the anonymous
   unions among them, bound in c ([class.union.anon]/1) */
AnalysisResult SemanticAnalysis::bind_anonymous_members(sema::Scope c,
                                                        SyntaxRef n,
                                                        sema::Class u)
{
    for (sema::Field m : u.members()) {
        const Entity &member = entity_table[m];
        if (!member.name) {
            const struct Type t = type_table[member.type.unqualified()];
            if (!member.bit_field && t.kind == Type::Kind::ClassType &&
                entity_table[t.entity].details().anonymous_object == m) {
                VTRY(r, bind_anonymous_members(c, n, class_of(t.entity)));
            }
            continue;
        }
        if (member.access != Access::Public)
            /* [class.union.anon]/1: "an anonymous union shall not have
               private or protected members" */
            return ill_formed(n,
                              "an anonymous union shall not have private or "
                              "protected members",
                              "class.union.anon");
        Optional<sema::Declared> prior = find_declared(c, member.name);
        if (prior && entity_table[prior].enclosing == c &&
            (entity_table[prior].kind == Entity::Kind::Variable ||
             entity_table[prior].kind == Entity::Kind::Function ||
             entity_table[prior].kind == Entity::Kind::Enumerator))
            /* [class.mem]/5: "A member shall not be declared twice in the
               member-specification" (clang: "member of anonymous union
               redeclares") */
            return ill_formed(n,
                              "a member of an anonymous union redeclares a "
                              "member of the class",
                              "class.mem");
        if (prior)
            return not_supported_because(
                n, "class.union.anon",
                "an anonymous union member whose name is already declared");
        entity_table.bind(c, member.name, m);
    }
    return AnalysisResult::WellFormed;
}

/* (class_definition) */
AnalysisResult SemanticAnalysis::class_definition(SyntaxRef n, TypeIndex &type)
{
    size_t errors = diagnostics.error_count;
    AnalysisResult r = class_definition_body(n, type);
    if (diagnostics.error_count != errors && type &&
        type_table[type].kind == Type::Kind::ClassType &&
        type_table[type].entity)
        classes_defined_with_errors.append(class_of(type_table[type].entity));
    return r;
}

bool SemanticAnalysis::class_defined_with_errors(sema::Class c) const
{
    return std::ranges::find(classes_defined_with_errors, c) !=
           classes_defined_with_errors.end();
}

AnalysisResult SemanticAnalysis::class_definition_body(SyntaxRef n,
                                                       TypeIndex &type)
{
    /* a class template's specialization defined while another class is
       (postpone_member_bodies, define_class_instantiation) */
    bool postpone = postpone_member_bodies;
    postpone_member_bodies = false;
    ScopedValue<bool> postponed_class(defining_class_postponed, postpone);
    sema::Scope postponed_scope = scope_at(current_scope);
    SyntaxRef postponed_declaration = current_declaration;
    /* (one instantiated while a member's declarator is analysed: that
       member's virt-specifiers and pure-specifier are not its members') */
    ScopedValue<bool> own_override(virt_override, false);
    ScopedValue<bool> own_final(virt_final, false);
    /* (nor is it in that member function template's declarator: a
       specialization's declarator completing a class, vector<_State>
       for _Compiler::_M_insert_bracket_matcher's local, leaves this
       class's noexcept-specifiers to its closing }) */
    ScopedValue<uint8_t> own_template_declarator(in_member_template_declarator,
                                                 0);
    ScopedValue<bool> own_pure(virt_pure, false);
    auto head = n.class_specifier().class_head();
    if (!head)
        return not_supported_because(n, "class.pre",
                                     "a class-specifier without a class-head");
    /* class-key attribute-specifier-seq_opt class-head-name ...: the
       alignment-specifiers left out of head_children, kept in alignas */
    OwnedArray<SyntaxElement> head_list;
    OwnedArray<SyntaxRef> alignas_list;
    /* [ext:gnu_attributes] a class's visibility("hidden") (its members'
       symbols', c_lowering::gnu_attributes), abi_tag (its name's,
       [abi:mangle.abi-tag]) and exclude_from_explicit_instantiation */
    GnuAttributeSet gnu;
    /* [ext:clang_ptrauth_vtable_pointer] the policies after the class-key */
    uint32_t ptrauth_policies = 0;
    /* the class-key first, then what follows it */
    for (auto c : head.elements()) {
        /* (a policy beside other attributes in one specifier: checked here,
           the rest by the branches below) */
        if (c.is_node() && !head_list.empty() && !ptrauth_vtable_specifier(c)) {
            VTRY(r, ptrauth_vtable_attributes(c, ptrauth_policies));
        }
        if (head_list.empty()) {
            head_list.append(c);
        } else if (alignment_attribute_seq(c)) {
            for (auto k : c.elements())
                if (k.is(SyntaxKind::AlignmentSpecifier))
                    alignas_list.append(k);
        } else if (c.is(SyntaxKind::AlignmentSpecifier)) {
            alignas_list.append(c);
        } else if (ptrauth_vtable_specifier(c)) {
            /* [ext:clang_ptrauth_vtable_pointer] */
            VTRY(r, ptrauth_vtable_attributes(c, ptrauth_policies));
        } else if (class_head_attributes_without_effect(c)) {
            /* [dcl.attr.deprecated] and the like: nothing generated */
        } else if (c.is_node() && gnu_or_without_effect(c)) {
            /* one attribute-specifier, or a seq of them */
            if (c.is(SyntaxKind::AttributeSpecifierSeq)) {
                for (auto each : c.elements()) {
                    VTRY(r, gnu_attribute_specifier(each, gnu));
                }
            } else {
                VTRY(r, gnu_attribute_specifier(c, gnu));
            }
        } else {
            /* [dcl.attr.fallthrough]/1, [dcl.attr.likelihood]/1: an
               attribute after the class-key appertains to the class; these
               "may be applied to" a statement only (clang: "cannot be
               applied to a declaration") */
            if (c.is_node() && (c.is(SyntaxKind::AttributeSpecifierSeq) ||
                                c.is(SyntaxKind::AttributeSpecifier)))
                if (TokenIndex t = statement_only_attribute(c.first_token(),
                                                            c.end_token()))
                    return ill_formed_at_token(
                        t, "this attribute cannot be applied to a declaration",
                        "dcl.attr");
            head_list.append(c);
        }
    }
    /* [ext:gnu_attributes] packed packs each member and aligned raises the
       class's alignment: its own, before the name or after the closing
       brace */
    /* (require_constant_initialization applies to global variables
       alone, clang's error elsewhere) */
    if (gnu.gnu_flags.has(GnuFlag::RequireConstantInitialization))
        return ill_formed(n,
                          "require_constant_initialization only applies to "
                          "variables with static or thread storage duration",
                          "ext.gnu");
    if (gnu.section || gnu.gnu_priority || gnu.gnu_cleanup ||
        gnu.gnu_flags.without(gnu_visibility_flags | GnuFlag::AbiTag |
                              GnuFlag::ExcludeFromExplicitInstantiation |
                              GnuFlag::Packed | GnuFlag::Dllimport))
        return not_supported_because(
            n, "ext.gnu",
            "a class-head attribute other than the handled ones, such as "
            "section");
    const SyntaxElement *head_children = head_list.data();
    auto head_count = head_list.size();
    if (!head_count || !head_children[0].is_token())
        return not_supported_because(
            n, "class.pre",
            "a class-head that does not start with a class-key");
    /* [class.pre]/1: "A class-specifier whose class-head omits the
       class-head-name defines an unnamed class."  It may have a
       base-clause ([class.pre]/1's grammar: class-head: class-key
       attribute-specifier-seq_opt base-clause_opt) */
    bool unnamed = head_count == 1 || head_children[1].base_clause();
    /* a using-declaration's variable, function or enumerator hides the class */
    bool using_hider = false;
    /* class-head-name: nested-name-specifier_opt class-name */
    TokenIndex head_name = 0;
    SyntaxRef head_qualifier = 0;
    SyntaxElement name_syntax;
    if (!unnamed)
        name_syntax = head_children[1];
    if (name_syntax.is_identifier()) {
        head_name = name_syntax.token();
    } else if (class_instantiating && name_syntax.simple_template_id()) {
        /* a partial or explicit specialization's definition, instantiated
           (instantiate_class): the template's name */
        head_name = name_syntax.first_token();
    } else if (auto qualified = name_syntax.qualified_class_head_name()) {
        if (!qualified.nested_name_specifier())
            return not_supported_because(
                n, "temp.spec",
                "a qualified class-head-name without a nested-name-specifier");
        if (qualified.identifier()) {
            head_qualifier = qualified.nested_name_specifier();
            head_name = qualified.identifier().token();
        } else if (class_instantiating && name_syntax.size() == 2 &&
                   qualified.class_name()) {
            head_qualifier = qualified.nested_name_specifier();
            head_name = qualified.class_name().first_token();
        } else {
            return not_supported_because(
                n, "temp.spec",
                "a qualified class-head-name that ends in neither an "
                "identifier nor an instantiated template-id");
        }
    } else if (!unnamed) {
        /* [class.pre]/3: a class-head-name that is a simple-template-id
           declares an explicit or a partial specialization, which only a
           template-head introduces (one ends right before the class-key) */
        TokenIndex key = n.first_token();
        bool after_head =
            key.index() > 0 &&
            (is_operator(tokens[key - 1], PreprocessingOpOrPunc::Greater) ||
             is_operator(tokens[key - 1],
                         PreprocessingOpOrPunc::GreaterGreater));
        if (name_syntax.simple_template_id() && !after_head)
            return ill_formed(n,
                              "a class declaration whose class-head-name is "
                              "a simple-template-id shall be an explicit or "
                              "partial specialization, introduced by "
                              "template<>",
                              "class.pre");
        return not_supported_because(
            n, "class.pre",
            "the class-head-name is not an identifier or a "
            "qualified name (an attribute that is not one "
            "without effect, or another form)");
    }
    /* [class.access]/6: the names of a qualified class-head and its
       base-clause are used by the class nominated's member */
    Optional<sema::Scope> head_context = access_class;
    if (head_qualifier)
        if (auto q = name_syntax.qualified_class_head_name())
            if (Optional<sema::Class> in =
                    qualifier_class(q.nested_name_specifier()))
                head_context = in.value().scope();
    ScopedValue<Optional<sema::Scope>> head_access(access_class, head_context);
    bool unresolved = false;
    if (head_qualifier && !head_context)
        if (auto q = name_syntax.qualified_class_head_name())
            for (auto part : q.nested_name_specifier().parts())
                unresolved |= part.name.is(SyntaxKind::SimpleTemplateId);
    ScopedValue<bool> head_unresolved(qualifier_unresolved, unresolved);
    bool is_final = false;
    uint32_t next = 2;
    if (unnamed)
        next = 1;
    if (!unnamed && head_count > next && head_children[next].is_identifier()) {
        OwnedBuffer spelling;
        tokens.spelling(head_children[next].token(), spelling.get());
        if (spelling.size() == 5 && !memcmp(spelling.data(), "final", 5)) {
            is_final = true;
            next++;
        }
    }
    bool has_bases =
        head_count == next + 1 && head_children[next].base_clause();
    if (head_count > next && !has_bases)
        /* a class-virt-specifier */
        return not_supported_because(
            n, "class.derived",
            "extra class-head parts, such as an unhandled virt-specifier");
    StandardKeyword key = head_children[0].keyword();
    if (!is_class_key(key))
        return not_supported_because(
            n, "class.pre", "a class-head whose first keyword is no class-key");
    /* #pragma pack caps the members' alignment; the other layout pragmas
       have no rules yet, for the classes in a region of one */
    uint8_t packing = tokens.layout_pragma_at(n.first_token());
    if (packing == 255)
        return not_supported_because(n, "cpp.pragma",
                                     "a class in a region of a layout pragma");
    /* [class.union]/1: "A union shall not have base classes." (clang's
       error) */
    if (key == StandardKeyword::Union && has_bases)
        return not_supported_because(n, "class.union",
                                     "a union with a base-clause");
    /* [class.nest]/1: "A class can be declared within another class.  A
       class so declared is called a nested class."  [class.local]/1: "A
       class can be declared within a function definition; such a class is
       called a local class."  Their members are analysed as a class of
       namespace scope's, but member functions (which would need a
       <nested-name> or <local-name> symbol) not yet */
    const Optional<sema::Class> outer = defining_class;
    sema::Scope scope = current_scope;
    if (outer)
        scope = scope_at(outer->index());
    if (head_qualifier && !class_instantiating) {
        /* [class.pre]/3: "If a class-head-name contains a
           nested-name-specifier, the class-specifier shall refer to a
           class that was previously declared directly in the class or
           namespace to which the nested-name-specifier refers, or in an
           element of the inline namespace set of that namespace (i.e., not
           merely inherited or introduced by a using-declaration), and the
           class-specifier shall appear in a namespace enclosing the
           previous declaration."  A member of a namespace; a nested class
           defined outside its class has no rules yet */
        /* [class.local]/3: a nested class of a local class may be defined
           in the function's block too */
        const bool in_function = at_block_scope() || function_state.active;
        if (outer || (in_function && !names_local_class(head_qualifier)))
            return ill_formed(
                n, "a qualified class definition inside a class or function",
                "class.pre");
        VTRY_VALUE(q, nested_name_specifier(head_qualifier));
        if (!is_namespace(declared_or_none(q.entity))) {
            /* [class.nest]/3: "If class X is defined in a namespace scope,
               a nested class Y may be declared in class X and later defined
               in the definition of class X or be later defined in a
               namespace scope enclosing the definition of class X." */
            Optional<sema::Declared> y =
                find_declared(q.entity, tokens.identifier(head_name));
            if (y && entity_table[y].details().hidden_type)
                y = declared_or_none(entity_table[y].details().hidden_type);
            /* [impl.clang] a base's member class the class has by a
               using-declaration (cwg284: struct D::X {} after using C::X)
               is defined as that base's: clang accepts it */
            if (y &&
                entity_table.bound_by_using(q.entity,
                                            tokens.identifier(head_name)) &&
                entity_table[y].kind == Entity::Kind::ClassType &&
                !entity_table[y].defined &&
                entity_table[entity_table[y].enclosing].kind ==
                    Entity::Kind::ClassType &&
                !entity_table[entity_table[y].enclosing].instantiation)
                q.entity = entity_table[y].enclosing;
            bool declared = y &&
                            entity_table[y].kind == Entity::Kind::ClassType &&
                            entity_table[y].enclosing == q.entity;
            /* [class.nest]/3 with [class.pre]/3: a complete class that
               declares no member of the name (a base's does not count) is
               clang's "no struct named 'X' in 'C'" */
            if (!y && entity_table[q.entity].kind == Entity::Kind::ClassType &&
                entity_table[q.entity].defined &&
                !entity_table[q.entity].instantiation &&
                !depends_on_template_parameter(entity_table[q.entity].type))
                return ill_formed_at_token(head_name,
                                           "a nested class defined outside "
                                           "its class shall be declared in "
                                           "that class",
                                           "class.nest");
            /* (X itself may be a nested class: X::Y::Z, a
               specialization's where a template's member is being defined
               for it) */
            sema::Scope around = entity_table[q.entity].enclosing;
            while (!around.namespace_scope() &&
                   entity_table[around].kind == Entity::Kind::ClassType &&
                   (!entity_table[around].instantiation ||
                    instantiation_depth ||
                    is_explicit_specialization(around.to_class())))
                around = around.parent();
            if (!declared ||
                entity_table[q.entity].kind != Entity::Kind::ClassType ||
                !around.namespace_scope()) {
                /* the class this would define is not known to be
                   incomplete from here on */
                if (declared) {
                    entity_table[y].kind = Entity::Kind::None;
                    note_held(*y);
                    entity_table.set(entity_table[y], &EntityDetails::size, 0);
                }
                return not_supported_because(
                    n, "class.nest",
                    "a nested class definition qualified by a class that "
                    "cannot take it");
            }
            scope = q.entity;
        } else {
            LookupResult found = lookup_in_namespace(
                q.entity, tokens.identifier(head_name), LookupFilter::Types);
            /* [class.pre]/3: the class-head-name of a qualified class
               definition names a class the namespace declared before:
               none, or a typedef-name, is ill-formed */
            bool definite =
                !found.unknown && !found.ambiguous && !found.unknown_entity;
            /* (a class a friend declaration introduced is invisible to
               the lookup but declared: not judged) */
            bool invisible =
                !found.entity &&
                entity_table.find(q.entity, tokens.identifier(head_name));
            for (const FriendRecord &f : friends)
                if (!found.entity && f.scope == q.entity &&
                    f.name == tokens.identifier(head_name))
                    invisible = true;
            if (definite && !invisible &&
                (!found.entity ||
                 entity_table[found.entity].kind == Entity::Kind::TypedefName))
                return ill_formed_at_token(head_name,
                                           "the class-head-name of a "
                                           "qualified class definition shall "
                                           "name a class declared in the "
                                           "nominated namespace",
                                           "class.pre");
            /* [impl.clang] a class only a friend declaration introduced
               in the namespace (invisible to its lookup) is the class
               defined: clang does not implement CWG165's rule that it is
               not nominable */
            /* [impl.clang] a class only a friend declaration named in the
               namespace (invisible to its lookup, no entity yet) is the
               class defined there: clang does not implement CWG165's rule
               that it is not nominable */
            bool friend_introduced = false;
            for (const FriendRecord &f : friends)
                if (invisible && !found.entity && f.scope == q.entity &&
                    f.name == tokens.identifier(head_name) &&
                    !entity_table.find(q.entity, f.name))
                    friend_introduced = true;
            if (friend_introduced && current_scope.encloses(q.entity)) {
                found.entity = {};
                found.found_in = q.entity;
            }
            /* [ext:using-declared class] [impl.clang]: one a
               using-declaration binds in the nominated namespace is defined
               as the class it names, from a namespace enclosing it */
            sema::Scope nominated = scope_at(q.entity);
            if (found.entity &&
                entity_table[found.entity].kind == Entity::Kind::ClassType &&
                entity_table[found.entity].enclosing != found.found_in &&
                !entity_table[found.entity].defined &&
                entity_table.bound_by_using(q.entity,
                                            tokens.identifier(head_name)) &&
                current_scope.encloses(declaring_scope(index_of(found.entity))))
                nominated = found.found_in =
                    declaring_scope(index_of(found.entity));
            if (friend_introduced && current_scope.encloses(q.entity)) {
                scope = q.entity;
            } else {
                /* [class.pre]/3: in a namespace that does not enclose the
                   nominated one, whatever its lookup found (a class a
                   using-declaration binds there too: clang's "cannot
                   define or redeclare 'H' here") */
                if (definite && found.entity &&
                    current_scope.namespace_scope() &&
                    !current_scope.encloses(q.entity))
                    return ill_formed_at_token(head_name,
                                               "a qualified class definition "
                                               "shall appear in a namespace "
                                               "enclosing its declaration",
                                               "class.pre");
                if (!found.entity ||
                    entity_table[found.entity].kind !=
                        Entity::Kind::ClassType ||
                    entity_table[found.entity].enclosing != found.found_in)
                    return not_supported_because(
                        n, "class.pre",
                        "a qualified class definition "
                        "with no matching class found");
                bool directly = true;
                for (sema::Scope y = found.found_in; y != nominated;
                     y = entity_table[y].enclosing)
                    if (y.is_global() || !entity_table[y].inline_)
                        directly = false;
                /* [impl.clang] in its own namespace: clang's extra
                   qualification warning, the class defined all the same */
                if (directly && current_scope == found.found_in) {
                    VTRY(r, extra_qualification(head_name));
                } else if (directly &&
                           !current_scope.encloses(found.found_in)) {
                    /* [class.pre]/3: "the class-specifier shall appear in a
                       namespace enclosing the previous declaration" */
                    return ill_formed_at_token(head_name,
                                               "a qualified class definition "
                                               "shall appear in a namespace "
                                               "enclosing its declaration",
                                               "class.pre");
                } else if (!directly && definite &&
                           !entity_table.bound_by_using(
                               q.entity, tokens.identifier(head_name))) {
                    /* (found by a using-directive: no member of the namespace,
                       clang's "no struct named 'E' in namespace") */
                    return ill_formed_at_token(
                        head_name,
                        "the class-head-name of a "
                        "qualified class definition shall "
                        "name a class declared in the "
                        "nominated namespace",
                        "class.pre");
                } else if (!directly ||
                           !current_scope.encloses(found.found_in)) {
                    entity_table[found.entity].kind = Entity::Kind::None;
                    note_held(found.entity.value());
                    entity_table.set(entity_table[found.entity],
                                     &EntityDetails::size, 0);
                    return not_supported_because(n, "class.pre",
                                                 "a qualified class definition "
                                                 "in a namespace that may not "
                                                 "define it");
                }
                scope = found.found_in;
            }
        }
    }
    /* a class template's specialization (instantiate_class): a class of
       the template's scope that no name binds there */
    uint32_t specialization = class_instantiating;
    class_instantiating = 0;
    /* [temp.inst]/2: "The implicit instantiation of a class template
       specialization causes the implicit instantiation of the
       declarations, but not of the definitions, of ... member classes":
       only declare them here, and define each where it must be complete. */
    if (!specialization && !head_qualifier && !unnamed && outer &&
        key != StandardKeyword::Union &&
        (outer->instantiated() ||
         (deferred_member_defining &&
          outer->index() == index_of(deferred_member_defining)) ||
         specializes_with_member_class(n, outer.value()))) {
        uint32_t member_name = tokens.identifier(head_name);
        Optional<sema::Declared> found = outer->scope().bound(member_name);
        if (!found) {
            sema::Class made =
                declare_class(outer->scope(), member_name, false);
            entity_table[made].access = declaration_access;
            found = made;
        }
        sema::Declared member = found.value();
        if (entity_table[member].kind == Entity::Kind::ClassType &&
            entity_table[member].enclosing == outer->index() &&
            !entity_table[member].defined) {
            /* (the class-head's attributes are the declaration's: a use that
               never defines it still mangles its abi_tag) */
            entity_table[member].gnu_flags |= gnu.gnu_flags;
            if (gnu.abi_tag)
                entity_table[member].abi_tag = gnu.abi_tag;
            deferred_member_classes.append(
                DeferredMemberClass{.member = member,
                                    .specifier = n,
                                    .declaration = current_declaration});
            type = entity_table[member].type.unqualified();
            return AnalysisResult::WellFormed;
        }
    }
    TokenIndex id = head_children[0].token();
    uint32_t name = 0;
    auto c = index_of(Optional<sema::Declared>{});
    if (specialization) {
        if (unnamed || outer)
            return not_supported_because(
                n, "temp.class",
                "an unnamed or nested class as a template specialization");
        id = head_name;
        name = tokens.identifier(id);
        /* (one named before its template was defined is the incomplete
           class made then) */
        c = instantiations[InstantiationRef::from_number(specialization)]
                .specialization;
        if (!c)
            c = new_class(name, scope);
        entity_table[c].linkage_of_name = Entity::Linkage::External;
        if (scope.within_unnamed_namespace())
            entity_table[c].linkage_of_name = Entity::Linkage::Internal;
        entity_table[c].type = QualifiedType::make(
            type_table.of_entity(Type::Kind::ClassType, c), cv_none);
        entity_table[c].instantiation =
            InstantiationRef::from_number(specialization);
        InstantiationRecord &record =
            instantiations[InstantiationRef::from_number(specialization)];
        record.specialization = c;
        /* [class.pre]/2: "The class-name is also bound in the scope of the
           class (template) itself; this is known as the
           injected-class-name."  The template-parameters' names with it,
           each its argument ([temp.arg.type]) */
        entity_table.bind(c, name, c);
        const FunctionTemplate &ft =
            function_templates[entity_table[record.template_entity]
                                   .template_record];
        /* (the template's abi_tag is its specializations' too) */
        if (ft.abi_tag)
            entity_table[c].abi_tag = ft.abi_tag;
        if (record.pattern) {
            /* a partial specialization's parameters, each the argument
               matching deduced */
            const FunctionTemplate &ps =
                function_templates[TemplateRef::from_number(record.pattern)];
            for (auto [i, argument] : enumerate(template_arguments.run(
                     record.first_deduced, ps.parameter_count)))
                bind_template_argument(scope_at(c),
                                       template_parameters_of(ps)[i].value(),
                                       argument);
        } else {
            for (auto [i, argument] : enumerate(template_arguments.run(
                     record.first_argument, ft.parameter_count)))
                bind_template_argument(scope_at(c),
                                       template_parameters_of(ft)[i].value(),
                                       argument);
        }
    } else if (!unnamed) {
        id = head_name;
        name = tokens.identifier(id);
        c = entity_table.find(scope, name);
        /* [basic.scope.hiding]/2: a variable, function or enumerator a
           using-declaration brought into the scope hides the class defined
           here (in either order, clang): the class is the one the name
           hides, if there is one already */
        if (c && entity_table.bound_by_using(scope, name) &&
            (entity_table[c].kind == Entity::Kind::Variable ||
             entity_table[c].kind == Entity::Kind::Function ||
             entity_table[c].kind == Entity::Kind::Enumerator)) {
            if (Optional<sema::Declared> hidden =
                    using_hidden_type_of(scope, name)) {
                using_hider = true;
                c = index_of(hidden);
            } else if (!entity_table[c].details().hidden_type) {
                /* the name brought hides no class: the class defined is the
                   first of the name, hidden in turn */
                using_hider = true;
                c = 0;
            }
        }
        /* a name a using-declaration brought into the scope: the class
           defined would conflict with it or, as a Microsoft extension,
           define the class it names */
        /* (not when the hider was resolved to the class it hides, declared
           in this scope: that class is the one defined) */
        if (c && !using_hider && entity_table.bound_by_using(scope, name)) {
            if (entity_table[c].kind == Entity::Kind::ClassType &&
                tokens.files.behavior.microsoft_extensions) {
                abandon(class_of(c));
            }
            /* [namespace.udecl]/12, [basic.scope.declarative]/4: a second
               class or enumeration of the name, in standard C++ (clang's
               "declaration conflicts with target of using declaration") */
            Entity::Kind bound = entity_table[c].kind;
            if (!tokens.files.behavior.microsoft_extensions &&
                entity_table[c].enclosing != scope &&
                (bound == Entity::Kind::ClassType ||
                 bound == Entity::Kind::Enumeration))
                return ill_formed_at_token(id,
                                           "a class definition conflicts "
                                           "with the target of a "
                                           "using-declaration in its scope",
                                           "basic.scope.declarative");
            return not_supported_because(
                n, "namespace.udecl",
                "a class definition of a name bound by a using-declaration");
        }
    }
    /* [basic.scope.hiding]/2: "If a class name or enumeration name and a
       variable, data member, function, or enumerator are declared in the same
       declarative region (in any order) with the same name ..., the class or
       enumeration name is hidden wherever the variable, data member, function,
       or enumerator name is visible.": the one that hides the class defined
       here */
    auto hider = index_of(Optional<sema::Declared>{});
    if (c && entity_table[c].enclosing == scope &&
        (entity_table[c].kind == Entity::Kind::Variable ||
         entity_table[c].kind == Entity::Kind::Function ||
         entity_table[c].kind == Entity::Kind::Enumerator ||
         /* (a function template's name: [temp.pre]/7 forbids only a
            class template beside it, cwg110) */
         (entity_table[c].kind == Entity::Kind::None &&
          names_function_template(declared_or_none(c))))) {
        hider = c;
        c = entity_table[c].details().hidden_type;
    }
    bool redeclared = false;
    if (specialization) {
    } else if (unnamed) {
        /* [basic.link]/4: an unnamed class has no linkage until a typedef
           names it for linkage purposes (declare) */
        c = new_class(0, scope);
        entity_table[c].type = QualifiedType::make(
            type_table.of_entity(Type::Kind::ClassType, c), cv_none);
        /* [impl.clang] one that is a member of a class has the class's
           linkage all the same: its Ut _ name is the same in every
           translation unit, and a specialization with it as an argument
           is the template's (func<foo::Ut_> linkonce_odr) */
        if (scope.class_scope())
            entity_table[c].linkage_of_name =
                entity_table[scope].linkage_of_name;
    } else if (c) {
        redeclared = true;
        Entity &prior = entity_table[c];
        if (prior.kind == Entity::Kind::None)
            return not_supported_because(n, "basic.scope.declarative",
                                         "a class definition of a name whose "
                                         "declaration was not analysed");
        if (prior.kind == Entity::Kind::TypedefName &&
            type_table[prior.type.unqualified()].kind ==
                Type::Kind::Fundamental)
            /* [dcl.typedef]/6: a typedef-name of a fundamental type is no
               class's name, and [basic.scope.declarative]/4 has no two
               declarations of one name beside the class and variable
               case */
            return ill_formed_at_token(id,
                                       "a class cannot be defined with the "
                                       "name of a typedef-name of another "
                                       "type in the same scope",
                                       "dcl.typedef");
        if (prior.kind != Entity::Kind::ClassType)
            /* a class and a variable or function of one name
               ([basic.scope.hiding]/2) */
            return ill_formed(
                n, "a class with the name of an entity that is no class",
                "basic.scope.hiding");
        /* [basic.def.odr]/1: "No translation unit shall contain more than
           one definition of any variable, function, class type,
           enumeration type, template, default argument for a parameter
           (for a function in a given scope), or default template
           argument." */
        if (prior.defined)
            return ill_formed_at_token(id,
                                       "no translation unit shall contain "
                                       "more than one definition of any "
                                       "class type",
                                       "basic.def.odr");
        /* [dcl.type.elab]/3: "The class-key or enum keyword present in
           the elaborated-type-specifier shall agree in kind with the
           declaration to which the name in the elaborated-type-specifier
           refers ... the union class-key shall be used to refer to a
           union" (an earlier declaration with another class-key) */
        if (entity_table[c].union_ != (key == StandardKeyword::Union))
            return ill_formed(n,
                              "the union class-key shall be used to refer to "
                              "a union, and only to one",
                              "dcl.type.elab");
    } else {
        c = new_class(name, scope);
        /* [basic.link]/2.3: a local class's name has no linkage; a nested
           class's is its enclosing class's */
        /* [basic.link]/4: a named class of namespace scope has the
           linkage of its namespace */
        if (is_namespace(declared_or_none(scope)) &&
            scope.within_unnamed_namespace())
            entity_table[c].linkage_of_name = Entity::Linkage::Internal;
        else if (is_namespace(declared_or_none(scope)))
            entity_table[c].linkage_of_name = Entity::Linkage::External;
        else if (outer)
            entity_table[c].linkage_of_name = outer->linkage_of_name();
        entity_table[c].type = QualifiedType::make(
            type_table.of_entity(Type::Kind::ClassType, c), cv_none);
        if (hider)
            entity_table.set(entity_table[hider], &EntityDetails::hidden_type,
                             c);
        else if (using_hider)
            hide_type_by_using(scope, name, declared_of(c));
        else
            entity_table.bind(scope, name, c);
    }
    if (outer) {
        /* [class.access.spec]/4: "When a member is redeclared within its
           class definition, the access specified at its redeclaration
           shall be the same as at its initial declaration." */
        if (redeclared && entity_table[c].enclosing == outer->index() &&
            entity_table[c].access != declaration_access)
            return ill_formed_at_token(id,
                                       "the access of a member's "
                                       "redeclaration within its class shall "
                                       "be the same as at its initial "
                                       "declaration",
                                       "class.access.spec");
        entity_table[c].access = declaration_access;
    }
    const sema::Class cls = class_of(c);
    entity_table.add_declaration(cls, current_declaration);
    entity_table[cls].gnu_flags |= gnu.gnu_flags;
    if (gnu.abi_tag)
        entity_table[cls].abi_tag = gnu.abi_tag;
    entity_table[cls].defined = true;
    class_definitions.resize_zeroed(cls.index().index() + 1);
    class_definitions[cls] = tokens[n.first_token()].location;
    /* [temp.friend]/4: member classes of a specialization befriended */
    member_friends_of(cls, false);
    entity_table[cls].final_ = is_final;
    entity_table[cls].union_ = key == StandardKeyword::Union;
    if (class_head_has_trivial_abi(head))
        entity_table[cls].trivial_abi_attribute = true;
    entity_table.set(entity_table[cls], &EntityDetails::class_key,
                     head_children[0].token());
    entity_table[cls].first_member = class_members.size();
    entity_table[cls].member_count = 0;
    type = cls.type().unqualified();

    /* [class.access]/3: "Members of a class defined with the keyword class
       are private by default.  Members of a class defined with the keywords
       struct or union are public by default." */
    Access access = Access::Public;
    if (key == StandardKeyword::Class)
        access = Access::Private;
    Access outer_access = declaration_access;
    defining_class = cls;
    /* [temp.spec]/6: a member-specification is checked */
    FlagSet checked(explicit_declaration_names, false);
    /* the enclosing class's analysis goes on after this one: its state
       back, and its members so far again after this class's, so that they
       stay one range of class_members */
    auto resume_outer = [&]() {
        defining_class = outer;
        declaration_access = outer_access;
        if (outer)
            make_members_contiguous(outer.value());
    };
    entity_table.set(entity_table[cls], &EntityDetails::first_base,
                     class_bases.size());
    entity_table.set(entity_table[cls], &EntityDetails::base_count, 0);
    AnalysisResult result = AnalysisResult::WellFormed;
    if (has_bases) {
        /* [basic.lookup.unqual]/7: the names of a class defined outside its
           class or namespace are looked up there (struct Y::X : B<X>) */
        sema::Scope bases_scope = current_scope;
        /* (not for a template's member class: [temp.dep]'s bases are not
           looked into here) */
        bool templated = specialization != 0;
        for (sema::Scope k = cls.enclosing(); !k.is_global() && !templated;
             k = k.parent())
            templated = entity_table[k].instantiation != 0;
        if (head_qualifier && !templated)
            bases_scope = cls.enclosing();
        ScopedValue<sema::Scope> nominated(current_scope, bases_scope);
        require_complete_class++;
        result = base_clause(cls, head_children[next], key);
        require_complete_class--;
    }
    uint32_t declared_alignment = entity_table[cls].details().forward_alignment;
    entity_table.set(entity_table[cls], &EntityDetails::requested_alignment,
                     trailing_class_alignment);
    entity_table.set(entity_table[cls], &EntityDetails::max_field_alignment,
                     packing);
    entity_table[cls].gnu_flags |= trailing_class_flags;
    trailing_class_alignment = 0;
    trailing_class_flags = {};
    if (gnu.aligned > entity_table[cls].details().requested_alignment)
        entity_table.set(entity_table[cls], &EntityDetails::requested_alignment,
                         static_cast<uint32_t>(gnu.aligned));
    for (SyntaxRef a : alignas_list) {
        uint64_t alignment = 0;
        if (result == AnalysisResult::WellFormed)
            result = alignment_specifier(a, alignment);
        if (alignment > entity_table[cls].details().requested_alignment)
            entity_table.set(entity_table[cls],
                             &EntityDetails::requested_alignment,
                             static_cast<uint32_t>(alignment));
    }
    /* [dcl.align]/6: "if any declaration of an entity has an
       alignment-specifier, every defining declaration of that entity shall
       specify an equivalent alignment" */
    if (result == AnalysisResult::WellFormed && declared_alignment &&
        entity_table[cls].details().requested_alignment != declared_alignment)
        result = ill_formed(n,
                            "if any declaration of an entity has an "
                            "alignment-specifier, every defining declaration "
                            "of that entity shall specify an equivalent "
                            "alignment",
                            "dcl.align");
    if (result != AnalysisResult::WellFormed) {
        resume_outer();
        abandon(cls);
        return result;
    }
    OwnedArray<SyntaxRef> bodies;
    EntityMark first_member_entity = entity_mark();
    size_t nested_start = nested_bodies.size();
    auto spec = n.class_specifier().member_specification();
    /* [temp.inst]/3: the member classes of a specialization whose
       definition waits for the specialization's (nested_class_awaits) */
    struct AwaitingMemberClass {
        SyntaxRef declaration;
        Access access = Access::Public;
    };
    OwnedArray<AwaitingMemberClass> awaiting;
    {
        ScopedValue members_first(defining_members_first, spec.first_token());
        ScopedValue members_end(defining_members_end, spec.end_token());
        ScopedValue in_bodies(defining_bodies, bodies);
        ScopedValue<Optional<sema::Class>> bodies_class(defining_bodies_class,
                                                        cls);
        size_t ill_formed_members_before =
            ill_formed_instantiated_members.size();
        for (auto member : spec.elements()) {
            if (member.is_token()) {
                switch (member.keyword()) {
                case StandardKeyword::Public:
                    access = Access::Public;
                    continue;
                case StandardKeyword::Protected:
                    access = Access::Protected;
                    continue;
                case StandardKeyword::Private:
                    access = Access::Private;
                    continue;
                default:
                    break;
                }
                if (member.is(PreprocessingOpOrPunc::Colon))
                    continue;
                result =
                    worse(result, not_supported_because(
                                      n, "class.mem",
                                      "a token in a member-specification that "
                                      "is no access specifier or colon"));
                continue;
            }
            if (member.is(SyntaxKind::Erroneous)) {
                /* [impl.clang] a member whose syntax error was reported:
                   dropped, the class goes on without it (parsed_completely) */
                entity_table[cls].member_ill_formed = true;
                /* (a specialization's error is the template's, reported
                   there: its instantiation recovers as the definition) */
                if (analysing && !cls.instantiated() && !instantiation_depth)
                    record_recovered_error();
                continue;
            }
            auto declaration = member.member_declaration();
            /* [temp.explicit]/3: an explicit instantiation appears at
               namespace scope, never in a member-specification ([impl.clang]
               a syntax error there) */
            if (!declaration && member.is(SyntaxKind::ExplicitInstantiation)) {
                entity_table[cls].member_ill_formed = true;
                if (analysing && !cls.instantiated() && !instantiation_depth)
                    result = worse(
                        result,
                        ill_formed(member,
                                   "an explicit instantiation shall appear "
                                   "at namespace scope",
                                   "temp.explicit"));
                else
                    result = worse(result, AnalysisResult::IllFormed);
                continue;
            }
            if (!declaration) {
                /* a node the grammar does not place here (unparsed, an
               explicit instantiation kept as an error) */
                result = worse(result,
                               not_supported_because(
                                   member, syntax_kind_subclause(member.kind()),
                                   "an element of a member-specification that "
                                   "is no member-declaration"));
                continue;
            }
            if (cls.instantiated() &&
                nested_class_awaits(cls, SyntaxRef(declaration), access)) {
                awaiting.append(AwaitingMemberClass{
                    .declaration = SyntaxRef(declaration), .access = access});
                continue;
            }
            EntityMark before_member = entity_mark();
            size_t errors_before = diagnostics.error_count;
            size_t refusals_before = unsupported.size();
            AnalysisResult declared =
                member_declaration(cls, declaration, access, bodies);
            /* [temp.inst]/1: a member refused only for a name an earlier
               ill-formed member of the specialization would have declared
               (typename foo::bar after typedef typename T::foo foo failed)
               is a follow-on: the instantiation is ill-formed already */
            bool follow_on = declared == AnalysisResult::Unsupported &&
                             specialization &&
                             unsupported.size() > refusals_before;
            for (size_t k = refusals_before;
                 follow_on && k < unsupported.size(); k++)
                follow_on = unsupported[k].follows_ill_formed_member;
            if (follow_on)
                declared = AnalysisResult::IllFormed;
            if (diagnostics.error_count != errors_before)
                entity_table[cls].member_ill_formed = true;
            /* [temp.inst]/3: a specialization's member class is declared, not
           defined, until its definition is needed: a nested class whose
           definition is ill-formed does not make the specialization so */
            /* (an anonymous union or struct, a class-specifier and no
               declarator, is defined with the specialization: never
               deferred) */
            bool anonymous_member = false;
            if (SyntaxRef only = sole_decl_specifier(declaration))
                anonymous_member =
                    only.is(SyntaxKind::ClassSpecifier) &&
                    declaration.size() == 2 &&
                    DeclarationTail(declaration, 0)
                        .second.is(PreprocessingOpOrPunc::Semicolon);
            if (declared == AnalysisResult::IllFormed && cls.instantiated() &&
                !anonymous_member)
                for (uint32_t i = 0; i < entities_created_since(before_member);
                     i++)
                    if (entity_table[entity_created_since(before_member, i)]
                                .enclosing == cls &&
                        entity_table[entity_created_since(before_member, i)]
                                .kind == Entity::Kind::None)
                        declared = not_supported_because(
                            declaration, "temp.inst",
                            "an invalid nested class of a "
                            "class template specialization");
            if (declared == AnalysisResult::IllFormed)
                entity_table[cls].member_ill_formed = true;
            if (declared == AnalysisResult::IllFormed && specialization &&
                diagnostics.error_count != errors_before)
                ill_formed_instantiated_members.append(
                    UnparsedRange{.first = declaration.first_token(),
                                  .end = declaration.end_token(),
                                  .scope = cls.scope(),
                                  .erroneous = true});
            /* [impl.clang] a member-declaration in error is an invalid
               member of a class clang goes on with: the class is
               completed and its uses analysed, its definition judged
               ill-formed at its end (recovered) */
            if (declared == AnalysisResult::IllFormed && !cls.instantiated() &&
                !instantiation_depth && analysing) {
                record_recovered_error();
                declared = AnalysisResult::WellFormed;
            }
            result = worse(result, declared);
        }
        ill_formed_instantiated_members.resize(ill_formed_members_before);
    }

    /* [class.mem]/7: complete at the closing }, where its bases and
       members get their offsets and the class its size
       ([abi:class-types]) */
    /* [class.virtual]: its virtual table, which the layout's
       initialization needs ([abi:class-types] I) */
    if (result == AnalysisResult::WellFormed)
        result = dynamic_class_record(cls, n);
    const char *layout_rule = "";
    if (tokens.files.behavior.microsoft_abi) {
        layout_rule = microsoft_class_layout_apply(*this, cls);
        /* [impl.msvc.layout] virtual bases (vbptr, vtordisp) are not
           modelled: the class keeps the Itanium layout, which the lowering's
           own vtables and base offsets follow; it is not cl.exe's, so such
           a class does not interoperate with MSVC-built code */
        if (layout_rule[0] && cls.has_virtual_bases())
            layout_rule = itanium_class_layout(*this, cls);
    } else
        layout_rule = itanium_class_layout(*this, cls);
    if (!layout_rule[0] && result == AnalysisResult::WellFormed)
        dynamic_class_offsets(cls);
    resume_outer();
    if (layout_rule[0] && result == AnalysisResult::WellFormed)
        result = not_supported_because(n, layout_rule,
                                       "a class whose layout is not computed");
    if (result == AnalysisResult::WellFormed)
        result = implicit_special_members(cls, n);
    if (result == AnalysisResult::WellFormed && !awaiting.empty()) {
        /* [temp.inst]/3: the specialization is complete: the member classes
           that need it so are defined now, in its scope */
        defining_class = cls;
        for (const AwaitingMemberClass &w : awaiting) {
            OwnedArray<SyntaxRef> nested_declaration_bodies;
            declaration_access = w.access;
            result =
                worse(result,
                      member_declaration(cls, MemberDeclaration(w.declaration),
                                         w.access, nested_declaration_bodies));
        }
        defining_class = outer;
        declaration_access = outer_access;
        if (outer)
            make_members_contiguous(outer.value());
    }
    if (result == AnalysisResult::WellFormed &&
        entity_table[cls].trivial_abi_attribute)
        entity_table[cls].trivial_abi = trivial_abi_applies(cls);
    if (result != AnalysisResult::WellFormed) {
        /* nothing is concluded about the class: its name finds nothing
           later declarations can use, and a type that names it (a typedef
           of it declared before) is neither complete nor incomplete */
        abandon(cls);
        return result;
    }
    /* [temp.friend]/4: the members of a specialization that friend
       declarations of a dependent type's member name */
    member_friends_of(cls, true);
    /* [temp.inst]/2: complete class template specializations that named c
       while c was being defined, now that c's layout is complete */
    {
        OwnedArray<DeferredClassInstantiation> remaining;
        OwnedArray<DeferredClassInstantiation> ready;
        for (const DeferredClassInstantiation &d :
             deferred_class_instantiations) {
            if (d.owner && d.owner.value() == cls)
                ready.append(d);
            else
                remaining.append(d);
        }
        deferred_class_instantiations =
            static_cast<OwnedArray<DeferredClassInstantiation> &&>(remaining);
        for (const DeferredClassInstantiation &d : ready) {
            if (!entity_table[d.specialization].defined &&
                !instantiations.at_index(d.index).defining) {
                /* [temp.inst]/2: named where no complete type was needed
                   (a pointer to it): the use that needs it complete
                   defines it, in complete_instantiation (LLVM's
                   DenseMapInfo<AffineExpr>, named by a member function's
                   parameter before its explicit specialization) */
                instantiations.at_index(d.index).lazy = true;
                instantiations.at_index(d.index).lazy_at = d.at;
            }
        }
    }
    /* [class.mem]/6: "A complete-class context of a class is a function
       body ... within the member-specification of the class": the bodies
       are analysed with the class complete */
    SyntaxRef outer_declaration = current_declaration;
    bool bodies_only_ill_formed = false;
    /* [class.local]: a local class's member functions are analysed inside
       the enclosing function's body, whose state is kept aside meanwhile
       (on the heap: this frame recurses once per nested class
       instantiation, [temp.inst]/17's 1024 levels must fit 8 MB) */
    OwnedObject<FunctionContext> enclosing_function(std::move(function_state));
    function_state = FunctionContext();
    OwnedArray<sema::Declared> enclosing_block_variables =
        static_cast<OwnedArray<sema::Declared> &&>(block_variables);
    block_variables = OwnedArray<sema::Declared>();
    sema::Scope enclosing_scope = current_scope;
    result = worse(result, member_default_arguments(cls));
    {
        /* (a static constexpr member function they call, whose body is
           among the class's, is defined on demand: abseil's
           noexcept(NoexceptCopyable())) */
        ScopedValue waiting(defining_bodies, bodies);
        ScopedValue<Optional<sema::Class>> waiting_class(defining_bodies_class,
                                                         cls);
        result = worse(result, member_noexcept_specifiers(cls));
    }
    current_declaration = outer_declaration;
    bool incomplete_argument = false;
    if (specialization) {
        const auto &instantiation =
            instantiations[InstantiationRef::from_number(specialization)];
        for (uint32_t i = 0; i < instantiation.argument_count; i++) {
            const auto &arg =
                template_arguments[instantiation.first_argument + i];
            if (arg.kind != TemplateArgument::KindT::Type)
                continue;
            const auto type2 = type_table[arg.type.unqualified()];
            /* no require_complete: an argument named only stays so
               ([temp.inst]/2) */
            if (type2.kind == Type::Kind::ClassType &&
                !entity_table[type2.entity].details().size) {
                incomplete_argument = true;
                break;
            }
        }
    }
    /* [temp.inst]/4: a member function of a class template's specialization
       is instantiated when it is used, not with the class (every one of
       libc++'s valarray expression templates, otherwise) */
    auto queue_body_until_used = [&](sema::Class owner, SyntaxRef body) {
        bool templated =
            incomplete_argument || specialization || templated_class(cls);
        if (body.function_definition().function_body().deleted())
            return false;
        /* OPTIMIZATION: an inline member function of an ordinary class in
           a header is analysed when it is odr-used, as a template's member
           ([temp.inst]/4); most never are, and their analysis was a quarter
           of the semantic tree of LLVM's TUs.  An error in an unused one is
           not diagnosed; the main file's are analysed with their class. */
        bool ordinary = false;
        if (!templated) {
            if (body.function_definition().function_body().defaulted() ||
                in_main_file(body.first_token()))
                return false;
            for (sema::Scope e = cls; !e.is_global(); e = e.parent())
                if (entity_table[e].kind == Entity::Kind::Function)
                    return false;
            ordinary = true;
        }
        for (uint32_t i = 0; i < entities_created_since(first_member_entity);
             i++) {
            sema::Declared f = entity_created_since(first_member_entity, i);
            Entity &member = entity_table[f];
            /* [dcl.spec.auto]/12: a deduced return type is deduced when
               the definition is instantiated, which a use of the member
               asks for (deduce_member_body_now) */
            if (member.kind != Entity::Kind::Function ||
                member.enclosing != owner || member.virtual_ ||
                !declared_by(declared_of(f), body))
                continue;
            if (ordinary &&
                (member.constexpr_ || member.placeholder_return ||
                 (member.gnu_flags & (GnuFlag::Used | GnuFlag::Constructor |
                                      GnuFlag::Destructor))))
                return false;
            /* [class.compare.default]/5: a defaulted operator<=> declares
               a defaulted operator== with the class, not with its use;
               member_function_body declares it, so it is not kept until
               used (EnumSet<E> == EnumSet<E> in V8) */
            if (member.details().implemented ==
                    PreprocessingOpOrPunc::Spaceship &&
                body.function_definition().function_body().defaulted())
                return false;
            /* [temp.inst]/3, /11: an unused member definition need
               not make a forward-declared template argument complete. */
            member.member_body_deferred = true;
            postponed_bodies.append(
                PostponedBody{.c = owner,
                              .body = body,
                              .scope = postponed_scope,
                              .declaration = postponed_declaration,
                              .function = f});
            return true;
        }
        return false;
    };
    if (outer && outer->declared()) {
        /* [class.mem]/6: a nested class's member function bodies are in
           the complete-class context of the enclosing class too: analysed
           at its closing } */
        for (SyntaxRef body : bodies)
            if (body)
                nested_bodies.append(DeferredBody{.c = cls, .body = body});
    } else if (postpone) {
        /* [temp.inst]/4: a member function's definition is instantiated
           where it is used; the class that named this specialization
           (template<class D> struct base { ... static_cast<D *>(this) ...
           }; struct d : base<d>) is complete only after it: the bodies
           wait for the end of the translation unit (instantiate_pending) */
        /* [dcl.spec.auto]/11: a body that needs the type of a member
           declared with a placeholder further down analyses that one first
           (deduce_member_body_now) */
        ScopedValue waiting(defining_bodies, bodies);
        ScopedValue<Optional<sema::Class>> waiting_class(defining_bodies_class,
                                                         cls);
        for (SyntaxRef body : bodies) {
            if (!body || queue_body_until_used(cls, body))
                continue;
            bool placeholder = false;
            Optional<sema::Declared> body_fn;
            for (uint32_t i = 0;
                 i < entities_created_since(first_member_entity); i++) {
                sema::Declared f = entity_created_since(first_member_entity, i);
                const Entity &member = entity_table[f];
                if (member.kind != Entity::Kind::Function ||
                    !declared_by(f, body))
                    continue;
                /* a specialization instantiated while the members were
                   declared (A<A<T>> in A<A<A<T>>>) has its functions in
                   the range too, declared by the same syntax: not them.
                   A friend's function is no member of c */
                if (member.enclosing == cls) {
                    body_fn = f;
                    placeholder = member.placeholder_return;
                    break;
                }
                if (!body_fn && entity_table[member.enclosing].kind !=
                                    Entity::Kind::ClassType) {
                    body_fn = f;
                    placeholder = member.placeholder_return;
                }
            }
            if (placeholder && !incomplete_argument) {
                SyntaxRef taken = body;
                for (SyntaxRef &other : bodies)
                    if (other == taken)
                        other = {};
                /* the outcome is kept on the member (defined, unsupported_body) */
                (void)instantiated_member_body(cls, taken);
                current_declaration = outer_declaration;
                continue;
            }
            /* [class.compare.default]/5: a defaulted operator<=> also defines
               the implicitly-declared operator==, so a use of == alone needs
               this body even if <=> itself is never used */
            if (body_fn &&
                entity_table[body_fn].details().implemented ==
                    PreprocessingOpOrPunc::Spaceship &&
                body.function_definition().function_body().defaulted()) {
                /* ... declared with the class, though the body waits: a ==
                   before the end of the translation unit finds it (V8's
                   TimeTicks : TimeBase<TimeTicks>, whose base TimeConstants'
                   == was found instead: every two times were equal) */
                (void)implicit_member_equality(cls,
                                               function_of(index_of(body_fn)));
                body_fn = {};
            }
            postponed_bodies.append(
                PostponedBody{.c = cls,
                              .body = body,
                              .scope = postponed_scope,
                              .declaration = postponed_declaration,
                              .function = body_fn});
        }
        for (size_t i = nested_start; i < nested_bodies.size(); i++) {
            PostponedBody b{.c = nested_bodies[i].c,
                            .body = nested_bodies[i].body,
                            .scope = postponed_scope,
                            .declaration = postponed_declaration};
            b.implicit = nested_bodies[i].implicit;
            postponed_bodies.append(b);
        }
        nested_bodies.resize(nested_start);
    } else {
        size_t nested_end = nested_bodies.size();
        bool quiet = cls.instantiated();
        bodies_only_ill_formed = result == AnalysisResult::WellFormed;
        /* (a specialization's, as above) */
        ScopedValue waiting(defining_bodies, bodies);
        ScopedValue<Optional<sema::Class>> waiting_class(defining_bodies_class,
                                                         cls);
        /* [class.mem]/6: the bodies of the class and of its nested
           classes are analysed in the order they are written ([impl.clang]
           parses them at the outermost class's closing brace): a nested
           class's member with a deduced return type (V8's LoadOp::Kind's
           defaulted auto operator<=>) is deduced before a later body of
           the enclosing class uses it */
        size_t next_nested = nested_start;
        auto nested_body = [&](size_t i) {
            DeferredBody nested = nested_bodies[i];
            if (nested.implicit) {
                AnalysisResult implicit =
                    implicit_definitions(nested.c, nested.body);
                if (result == AnalysisResult::WellFormed ||
                    implicit != AnalysisResult::WellFormed)
                    result = worse(result, implicit);
                current_declaration = outer_declaration;
                return;
            }
            /* [temp.inst]/4: a nested class's members' too */
            /* (where an argument was incomplete: an explicit instantiation
               takes the others' verdicts here) */
            if (quiet && incomplete_argument &&
                queue_body_until_used(nested.c, nested.body))
                return;
            if (quiet)
                /* the outcome is kept on the member (defined, unsupported_body) */
                (void)instantiated_member_body(nested.c, nested.body);
            else
                result =
                    worse(result, member_function_body(nested.c, nested.body));
            current_declaration = outer_declaration;
        };
        for (SyntaxRef &queued : bodies) {
            SyntaxRef body = queued;
            if (!body)
                continue;
            while (next_nested < nested_end &&
                   nested_bodies[next_nested].body.first_token() <
                       body.first_token())
                nested_body(next_nested++);
            if (queue_body_until_used(cls, body))
                continue;
            if (quiet) {
                queued = {};
                /* the outcome is kept on the member (defined, unsupported_body) */
                (void)instantiated_member_body(cls, body);
            } else
                result = worse(result, member_function_body(cls, body));
            current_declaration = outer_declaration;
        }
        while (next_nested < nested_end)
            nested_body(next_nested++);
        nested_bodies.resize(nested_start);
    }
    /* [dcl.meaning]: a class whose members are all declared and only
       whose member function bodies are ill-formed is a complete class
       the declarations after it use ([impl.clang] clang recovers) */
    bodies_only_ill_formed =
        bodies_only_ill_formed && result == AnalysisResult::IllFormed;
    if (result == AnalysisResult::WellFormed || bodies_only_ill_formed) {
        if (postpone) {
            PostponedBody b;
            b.c = cls;
            b.body = n;
            b.scope = postponed_scope;
            b.declaration = postponed_declaration;
            b.implicit = true;
            postponed_bodies.append(b);
        } else if (outer && outer->declared() && !cls.instantiated() &&
                   !outer->instantiated() && cls.name() &&
                   default_initializer_names_later_member(cls)) {
            /* [class.mem]/6: a default member initializer of a nested
               class is a complete-class context of the enclosing class:
               the constructors that use it are defined at its closing }
               (llvm's RegisterBankInfo::InstructionMapping, whose ID =
               InvalidMappingID names a later member of the enclosing
               class).  Only when one names what lookup does not find yet:
               other analyses ask for the constructors before (not an
               anonymous class, whose union members' names lookup does not
               see here, nor a specialization's) */
            DeferredBody d{.c = cls, .body = n};
            d.implicit = true;
            nested_bodies.append(d);
        } else {
            AnalysisResult implicit = implicit_definitions(cls, n);
            if (result == AnalysisResult::WellFormed ||
                implicit != AnalysisResult::WellFormed)
                result = worse(result, implicit);
        }
    }
    /* [impl.clang] one policy, on a polymorphic class with no polymorphic
       base */
    if (ptrauth_policies > 1 && result == AnalysisResult::WellFormed)
        result = ill_formed(
            n, "multiple vtable pointer authentication policies", "ext.clang");
    if (ptrauth_policies && result == AnalysisResult::WellFormed)
        result = ptrauth_vtable_class(n, cls);
    current_declaration = outer_declaration;
    function_state = std::move(*enclosing_function);
    block_variables =
        static_cast<OwnedArray<sema::Declared> &&>(enclosing_block_variables);
    current_scope = enclosing_scope;
    class_kept_ill_formed =
        bodies_only_ill_formed && result == AnalysisResult::IllFormed;
    if (class_kept_ill_formed)
        classes_kept_ill_formed.append(cls);
    if (result != AnalysisResult::WellFormed && !class_kept_ill_formed) {
        abandon(cls);
    }
    return result;
}

/*
 * [dcl.type.elab]:
 *
 *     elaborated-type-specifier:
 *         class-key attribute-specifier-seq_opt nested-name-specifier_opt identifier
 *
 * [basic.lookup.elab]/2: the identifier is looked up; a class found is the
 * type.  [dcl.type.elab]/2 (with [basic.scope.pdecl]/7): if none is
 * found, the declaration `class-key identifier ;` declares the class in
 * the scope (an incomplete class), as does any other at namespace scope.
 */
AnalysisResult
SemanticAnalysis::elaborated_type_specifier(ElaboratedTypeSpecifier n,
                                            TypeIndex &type)
{
    /* the attribute-specifier-seq (or GNU attributes, libc++'s
       _LIBCPP_EXPORTED_FROM_ABI) after the class-key: left out when none
       changes what vcc generates (class_head_attributes_without_effect) */
    SyntaxElement attribute;
    if (n.size() > 2)
        attribute = first_element(n.elements(1));
    bool passed_over = false;
    GnuFlags visibility;
    uint64_t forward_alignment = 0;
    if (attribute && class_head_attributes_without_effect(attribute)) {
        passed_over = true;
    } else if (attribute && (alignment_attribute_seq(attribute) ||
                             attribute.is(SyntaxKind::AlignmentSpecifier))) {
        /* [dcl.align]/6: "if any declaration of an entity has an
           alignment-specifier, every defining declaration of that entity
           shall specify an equivalent alignment": the definition's sets
           the class's (clang's NamespaceAndPrefixStorage); this one's is
           kept for the definition to check (class_definition) */
        auto specifier = [&](SyntaxRef a) -> AnalysisResult {
            uint64_t alignment = 0;
            VTRY(r, alignment_specifier(a, alignment));
            common::keep_max(forward_alignment, alignment);
            return AnalysisResult::WellFormed;
        };
        if (attribute.is(SyntaxKind::AlignmentSpecifier)) {
            VTRY(r, specifier(attribute));
        } else {
            for (auto a : attribute.elements())
                if (a.is(SyntaxKind::AlignmentSpecifier)) {
                    VTRY(r, specifier(a));
                }
        }
        passed_over = true;
    } else if (attribute && attribute.is(SyntaxKind::GnuAttributeSpecifier)) {
        /* [ext:gnu_attributes] visibility("hidden") (libc++'s
           _LIBCPP_HIDDEN) in a class's forward or friend declaration: the
           class's, which its definition keeps; type_visibility("default")
           (libc++abi's _LIBCXXABI_TYPE_VIS) sets no flag: it has no
           effect on the symbols vcc emits */
        GnuAttributeSet gnu;
        VTRY(g, gnu_attribute_specifier(attribute, gnu));
        /* (__attribute__ ( ( name: the one that sets no flag is no other
           ignored attribute, which clang may reject) */
        OwnedBuffer name;
        tokens.spelling(attribute.first_token() + 3, name.get());
        bool flagless =
            name.size() == 15 && !memcmp(name.data(), "type_visibility", 15);
        flagless =
            flagless || (name.size() == 19 &&
                         !memcmp(name.data(), "__type_visibility__", 19));
        if (!gnu.aligned && !gnu.section && !gnu.gnu_priority &&
            !gnu.gnu_cleanup && (gnu.gnu_flags || flagless) &&
            !gnu.gnu_flags.without(gnu_visibility_flags)) {
            passed_over = true;
            visibility = gnu.gnu_flags;
        }
    }
    bool trivial_abi = attribute && names_trivial_abi(attribute);
    auto declared = [&](sema::Declared k) -> AnalysisResult {
        redeclarations.append(
            {.entity = k, .location = tokens[n.first_token()].location});
        if (forward_alignment) {
            /* [dcl.align]/6: after the definition, only the alignment it
               specified */
            if (entity_table[k].defined || entity_table[k].details().size) {
                /* [dcl.align]/6: the alignment the definition has */
                if (entity_table[k].details().size &&
                    entity_table[k].details().alignment != forward_alignment)
                    return ill_formed(n,
                                      "a redeclaration shall specify the "
                                      "alignment the definition has",
                                      "dcl.align");
            } else {
                entity_table.set(entity_table[k],
                                 &EntityDetails::forward_alignment,
                                 static_cast<uint32_t>(forward_alignment));
            }
        }
        if (trivial_abi)
            entity_table[k].trivial_abi_attribute = true;
        if (visibility) {
            entity_table[k].gnu_flags -= gnu_visibility_flags;
            entity_table[k].gnu_flags |= visibility;
        }
        return AnalysisResult::WellFormed;
    };
    SyntaxElement skipped;
    if (passed_over)
        skipped = attribute;
    ElaboratedParts parts(n, skipped);
    StandardKeyword key = leading_keyword(n);
    if (!is_class_key(key))
        return not_supported_because(
            n, "dcl.type.elab",
            "an elaborated-type-specifier without a class-key");
    bool is_union = key == StandardKeyword::Union;
    if (!parts.others && parts.count == 2 && parts.qualifier &&
        parts.identifier) {
        /* [basic.lookup.elab]/3: "If the elaborated-type-specifier has a
           nested-name-specifier, qualified name lookup is performed, as
           described in [basic.lookup.qual], but ignoring any non-type names
           that have been declared.  If the name lookup does not find a
           previously declared type-name, the elaborated-type-specifier is
           ill-formed." */
        VTRY_VALUE(q, nested_name_specifier(parts.qualifier, true));
        TokenIndex t = parts.identifier.token();
        /* [temp.dep.type]/9: of a dependent class (struct X<T>::Y), a
           member of an unknown specialization, looked up when the
           template is instantiated */
        if (q.dependent) {
            /* (by its class-key: struct T::X is not typename T::X, nor
               union T::X, [temp.over.link]) */
            type = dependent_written_type(n);
            return AnalysisResult::WellFormed;
        }
        LookupResult found = lookup_qualified(q.entity, tokens.identifier(t),
                                              LookupFilter::Types);
        if (found.ambiguous)
            return ill_formed_at_token(t,
                                       "the use of a name is ill-formed if "
                                       "it does not allow a unique "
                                       "declaration to be chosen from those "
                                       "found in the namespaces",
                                       "namespace.qual");
        auto c = index_of(found.entity);
        /* one not found may be declared by a declaration analysis has no
           rules for */
        /* [class.qual]/2: the injected-class-name of the nominated class
           is a type when an elaborated-type-specifier names it
           (`struct A::A a2;`) */
        if (!c && !is_namespace(declared_or_none(q.entity)) &&
            entity_table[q.entity].kind == Entity::Kind::ClassType &&
            tokens.identifier(t) == entity_table[q.entity].name)
            c = q.entity;
        if (!c && !found.unknown &&
            !unparsed_may_declare_in(tokens.identifier(t), q.entity))
            return ill_formed_at_token(t,
                                       "if the name lookup does not find a "
                                       "previously declared type-name, the "
                                       "elaborated-type-specifier is "
                                       "ill-formed",
                                       "basic.lookup.elab");
        if (!c)
            return not_supported_because(
                n, "basic.lookup.elab",
                "a qualified elaborated class name that was not found");
        if (entity_table[c].kind == Entity::Kind::TypedefName)
            /* [dcl.type.elab]/2: "If the identifier or simple-template-id
               resolves to a typedef-name ..., the elaborated-type-specifier
               is ill-formed." */
            return ill_formed_at_token(t,
                                       "if the identifier resolves to a "
                                       "typedef-name, the "
                                       "elaborated-type-specifier is "
                                       "ill-formed",
                                       "dcl.type.elab");
        if (entity_table[c].kind != Entity::Kind::ClassType)
            return not_supported_because(
                n, "basic.lookup.elab",
                "a qualified elaborated class name that is not a class");
        if (entity_table[c].union_ != is_union)
            return ill_formed(n,
                              "the union class-key shall be used to refer to a "
                              "union, and only to one",
                              "dcl.type.elab");
        used(t, c);
        type = entity_table[c].type.unqualified();
        return AnalysisResult::WellFormed;
    }
    uint32_t expected = 1;
    if (parts.qualifier)
        expected++;
    if (parts.qualifier && parts.template_keyword)
        expected++;
    bool is_template_id = !parts.others && parts.template_id &&
                          !parts.identifier && parts.count == expected;
    if (is_template_id) {
        /* [dcl.type.elab]/1: class-key nested-name-specifier_opt template_opt
           simple-template-id */
        /* [ext:clang_later_edition_features] the template keyword outside
           a template before C++11 (CWG 468) */
        if (parts.template_keyword && !instantiation_depth &&
            !tokens.files.behavior.has(LanguageFeature::RvalueReferences)) {
            VTRY(r, extension_used(DiagnosticId::SemaCxx11Extension,
                                   parts.template_keyword.token(),
                                   "uses of the template keyword outside a "
                                   "template"));
        }
        sema::Scope scope = global_scope();
        bool qualified = false;
        if (parts.qualifier) {
            VTRY_VALUE(q, nested_name_specifier(parts.qualifier, true));
            /* [temp.dep.type]/9: struct X<T>::Y<U>, as the identifier's */
            if (q.dependent) {
                type = dependent_written_type(n);
                return AnalysisResult::WellFormed;
            }
            scope = q.entity;
            qualified = true;
        }
        /* [dcl.type.elab]/3: the template-id names a class template's
           specialization, never an alias template's (with the template
           keyword in an instantiation, where the qualifier was dependent) */
        if (parts.template_keyword && instantiation_depth) {
            SyntaxElement name =
                parts.template_id.simple_template_id().template_name();
            Optional<sema::Declared> named;
            if (name) {
                uint32_t identifier = tokens.identifier(name.token());
                LookupResult x;
                if (qualified)
                    x = lookup_qualified(scope, identifier, LookupFilter::Any);
                else
                    x = lookup_unqualified(identifier, LookupFilter::Any);
                named = x.entity;
                if (!named)
                    named = x.unknown_entity;
            }
            if (!named)
                return not_supported_because(
                    n, "dcl.type.elab",
                    "an elaborated-type-specifier of an unhandled form");
            if (alias_template_of(named))
                return ill_formed(n,
                                  "an elaborated-type-specifier shall not "
                                  "name an alias template",
                                  "dcl.type.elab");
        }
        TypeIndex t = 0;
        AnalysisResult r = with_value(
            injected_template_id, InjectedTemplateId::Elaborated, [&] {
                return template_type(parts.template_id, scope, qualified, t);
            });
        if (r != AnalysisResult::WellFormed)
            return r;
        if (type_table[t].kind == Type::Kind::Dependent)
            return not_supported_because(
                n, "dcl.type.elab",
                "a dependent elaborated-type-specifier with a "
                "simple-template-id");
        if (type_table[t].kind != Type::Kind::ClassType)
            return ill_formed(n,
                              "an elaborated-type-specifier with a "
                              "simple-template-id shall name a class",
                              "dcl.type.elab");
        const sema::Class c = class_of(type_table[t].entity);
        if (c.is_union() != is_union)
            return ill_formed(n,
                              "the union class-key shall be used to refer to a "
                              "union, and only to one",
                              "dcl.type.elab");
        type = t;
        return AnalysisResult::WellFormed;
    }
    if (parts.others || parts.count != 1 || !parts.identifier)
        return not_supported_because(
            n, "dcl.type.elab",
            "an elaborated-type-specifier of an unhandled form");
    TokenIndex id = parts.identifier.token();
    uint32_t name = tokens.identifier(id);
    bool sole = sole_elaborated == n;
    /* [basic.scope.pdecl]/7.2: "if the elaborated-type-specifier is used in
       the decl-specifier-seq or parameter-declaration-clause of a function
       defined in namespace scope, the identifier is declared as a
       class-name in the namespace that contains the declaration;
       otherwise, except as a friend declaration, the identifier is
       declared in the smallest namespace or block scope that contains the
       declaration": the scope a class it declares is declared in */
    sema::Scope target = scope_at(current_scope);
    while (entity_table[target].kind == Entity::Kind::BlockScope &&
           entity_table[target].template_scope)
        target = target.parent();
    if (target.namespace_scope() && defining_class) {
        target = scope_of(defining_class);
        while (!target.namespace_scope() &&
               entity_table[target].kind == Entity::Kind::ClassType)
            target = target.parent();
    }
    /* a function parameter scope (a mem-initializer's expressions) is no
       block; a class's scope declares no class of an elaborated-type-specifier
       ([basic.scope.pdecl]/7.2) but the lookup of [basic.lookup.elab]/2
       may find one declared before: a class is named then, not declared */
    bool declarable = target.namespace_scope() ||
                      (entity_table[target].kind == Entity::Kind::BlockScope &&
                       !entity_table[target].parameter_scope);
    /* ([basic.scope.pdecl]/7.2: in a member's declaration, the smallest
       namespace or block scope around the class, a class template's too
       (its definition declares it [impl.clang]); not of an instantiation,
       whose template declared it) */
    if (!declarable && !sole && !instantiation_depth) {
        sema::Scope around = target;
        while (entity_table[around].kind == Entity::Kind::ClassType &&
               !entity_table[around].instantiation)
            around = around.parent();
        if (around.namespace_scope()) {
            target = around;
            declarable = true;
        }
    }
    /* (in a class-specifier the class declares it, wherever current_scope
       is: a member class defined on demand is analysed in its
       specialization's) */
    if (!declarable && sole && !defining_class)
        return not_supported_because(n, "basic.scope.pdecl",
                                     "an elaborated class declaration in a "
                                     "scope that cannot declare it");
    auto c = index_of(Optional<sema::Declared>{});
    if (sole && defining_class) {
        /* [class.nest]: a nested class declared; one declared before in
           the class is named again */
        Optional<sema::Declared> e4 = scope_of(defining_class).bound(name);
        if (e4 && entity_table[e4].details().hidden_type)
            e4 = declared_or_none(entity_table[e4].details().hidden_type);
        if (!e4) {
            /* [class.nest]/3: "If class X is defined in a namespace scope,
               a nested class Y may be declared in class X and later defined
               in the definition of class X or be later defined in a
               namespace scope enclosing the definition of class X." */
            c = declare_class(scope_of(defining_class), name, is_union,
                              n.first_token());
            entity_table[c].access = declaration_access;
            entity_table[c].linkage_of_name =
                entity_table[scope_of(defining_class)].linkage_of_name;
            type = entity_table[c].type.unqualified();
            return declared(declared_of(c));
        }
        if (entity_table[e4].kind != Entity::Kind::ClassType ||
            entity_table[e4].enclosing != scope_of(defining_class))
            return not_supported_because(
                n, "class.nest",
                "a nested class declaration of a name bound to something else");
        c = index_of(e4);
    } else if (sole) {
        /* [basic.scope.pdecl]/7.1: only the scope that contains the
           declaration is searched: a class of an enclosing scope is not
           the one declared */
        Optional<sema::Declared> e3 = target.bound(name);
        /* [namespace.udecl]/12, [basic.scope.declarative]/4: struct s;
           where a using-declaration named another class or enumeration
           (clang's "declaration conflicts with target of using
           declaration") */
        if (e3 && !tokens.files.behavior.microsoft_extensions &&
            entity_table.bound_by_using(target, name) &&
            entity_table[*e3].enclosing != target &&
            (entity_table[*e3].kind == Entity::Kind::ClassType ||
             entity_table[*e3].kind == Entity::Kind::Enumeration))
            return ill_formed(n,
                              "a class declaration conflicts with the "
                              "target of a using-declaration in its scope",
                              "basic.scope.declarative");
        /* [basic.scope.declarative]/4: a class and a namespace of the
           same name in one scope (namespace A {} class A;) */
        if (e3 && is_namespace(e3) &&
            !entity_table.bound_by_using(target, name))
            return ill_formed(n,
                              "a class declared with the name of a namespace "
                              "in the same scope",
                              "basic.scope.declarative");
        if (e3 && (entity_table[*e3].kind == Entity::Kind::None ||
                   entity_table.bound_by_using(target, name)))
            return not_supported_because(
                n, "basic.lookup.elab",
                "a class declaration of a name bound by using or by a "
                "declaration that was not analysed");
        if (e3 && entity_table[*e3].kind == Entity::Kind::ClassType &&
            entity_table[*e3].enclosing == target) {
            c = e3->index();
        } else if (e3 && entity_table[*e3].details().hidden_type) {
            c = entity_table[*e3].details().hidden_type;
            if (entity_table[c].kind != Entity::Kind::ClassType)
                return not_supported_because(
                    n, "basic.lookup.elab",
                    "a hidden class name that does not refer to a class");
        } else if (e3 && entity_table[*e3].kind != Entity::Kind::Variable &&
                   entity_table[*e3].kind != Entity::Kind::Function) {
            /* a typedef-name, an enumeration, a namespace of the name:
               clang's error, by more than one rule */
            return not_supported_because(
                n, "basic.lookup.elab",
                "a class declaration of a name bound to a non-class, "
                "non-variable, non-function entity");
        } else {
            c = declare_class(scope_at(target), name, is_union,
                              n.first_token());
            type = entity_table[c].type.unqualified();
            return declared(declared_of(c));
        }
    } else {
        /* [basic.lookup.elab]/2: "If the elaborated-type-specifier has no
           nested-name-specifier, and unless the elaborated-type-specifier
           appears in a declaration with the following form:" class-key
           attribute-specifier-seq_opt identifier ; "the identifier is looked up
           according to [basic.lookup.unqual] but ignoring any non-type names
           that have been declared. ... If the elaborated-type-specifier is
           introduced by the class-key and this lookup does not find a
           previously declared type-name, or if the elaborated-type-specifier
           appears in a declaration with the form" above, "the
           elaborated-type-specifier is a declaration that introduces the
           class-name as described in [basic.scope.pdecl]." */
        LookupResult found = lookup_unqualified(name, LookupFilter::Types);
        if (found.ambiguous && found.naming_class)
            return ambiguous_member_name(id);
        if (found.ambiguous)
            return ill_formed_at_token(id,
                                       "a name found in two different "
                                       "namespaces whose declarations do not "
                                       "declare the same entity is ill-formed",
                                       "namespace.udir");
        /* (an instantiation's lookup stops at the template's definition,
           where this elaborated-type-specifier, finding no class, declared
           one in target: a class of the name declared in target since is
           that one, redeclared (LLVM's `size_t (*)(class IO &, T &)` in a
           class template before class IO)) */
        /* (in a class template's instance a class the elaborated-type-specifier
           declares is the namespace's around the classes, as in the
           template's definition) */
        sema::Scope place = target;
        bool placeable = declarable;
        if (!placeable && instantiation_depth) {
            sema::Scope around = target;
            while (entity_table[around].kind == Entity::Kind::ClassType)
                around = around.parent();
            if (around.namespace_scope()) {
                place = around;
                placeable = true;
            }
        }
        if (found.unknown && found.declared_late && instantiation_depth) {
            TokenIndex horizon = lookup_horizon;
            LookupResult all;
            {
                ScopedValue<TokenIndex> unbounded(lookup_horizon, TokenIndex());
                all = lookup_unqualified(name, LookupFilter::Types);
            }
            if (all.entity && !all.unknown && !all.ambiguous &&
                entity_table[all.entity].kind == Entity::Kind::ClassType &&
                placeable && entity_table[all.entity].enclosing == place &&
                declaring_token(all.entity.value()) >= horizon)
                found = all;
        }
        if (found.unknown)
            return not_supported_because(
                n, "basic.lookup.elab",
                "an elaborated class name whose lookup is unknown");
        c = index_of(found.entity);
        /* ([basic.scope.pdecl]/7.2 in an instantiation: the template's own
           analysis left this elaborated-type-specifier of a member's
           parameter for the instance, which declares the class in the
           namespace around the classes; one declared there before is
           that class) */
        if (!c && !declarable && placeable) {
            LookupResult all;
            {
                ScopedValue<TokenIndex> unbounded(lookup_horizon, TokenIndex());
                all = lookup_unqualified(name, LookupFilter::Types);
            }
            if (all.entity && !all.unknown && !all.ambiguous &&
                entity_table[all.entity].kind == Entity::Kind::ClassType) {
                c = index_of(all.entity);
            } else if (!all.entity && !all.unknown && !all.ambiguous) {
                target = place;
                declarable = true;
            }
        }
        if (!c) {
            if (!declarable)
                return not_supported_because(
                    n, "basic.scope.pdecl",
                    "an undeclared elaborated class name in a scope that "
                    "cannot declare it");
            /* declared in target; a name bound there by a declaration
               analysis did not follow, or by a using-declaration, may be
               the class's */
            Optional<sema::Declared> e2 = find_declared(target, name);
            if (e2 && (entity_table[e2].kind == Entity::Kind::None ||
                       entity_table.bound_by_using(target, name)))
                return not_supported_because(
                    n, "basic.lookup.elab",
                    "an undeclared elaborated class name bound by using or by "
                    "a declaration that was not analysed");
            c = declare_class(scope_at(target), name, is_union,
                              n.first_token());
            type = entity_table[c].type.unqualified();
            return declared(declared_of(c));
        }
        /* a class-name a member typedef of its own name redefines
           (typedef struct A { } A;) is still the class's for struct A */
        if (entity_table[c].kind == Entity::Kind::TypedefName &&
            entity_table[c].details().hidden_type)
            c = entity_table[c].details().hidden_type;
        if (entity_table[c].kind == Entity::Kind::TypedefName)
            /* [dcl.type.elab]/2: "If the identifier or simple-template-id
               resolves to a typedef-name, the elaborated-type-specifier is
               ill-formed." */
            return ill_formed_at_token(id,
                                       "if the identifier resolves to a "
                                       "typedef-name, the "
                                       "elaborated-type-specifier is "
                                       "ill-formed",
                                       "dcl.type.elab");
        /* [dcl.type.elab]/3: the class-key agrees with the declaration */
        if (entity_table[c].kind == Entity::Kind::Enumeration)
            return ill_formed_at_token(id, "a class-key names an enumeration",
                                       "dcl.type.elab");
        if (entity_table[c].kind != Entity::Kind::ClassType)
            return not_supported_because(
                n, "basic.lookup.elab",
                "an elaborated class name that refers to a non-class");
    }
    /* [dcl.type.elab]/3: "The class-key or enum keyword present in the
       elaborated-type-specifier shall agree in kind with the declaration to
       which the name in the elaborated-type-specifier refers ... the union
       class-key shall be used to refer to a union" */
    if (entity_table[c].union_ != is_union)
        return ill_formed(n,
                          "the union class-key shall be used to refer to a "
                          "union, and only to one",
                          "dcl.type.elab");
    used(id, c);
    type = entity_table[c].type.unqualified();
    return declared(declared_of(c));
}

/*
 * [basic.scope.pdecl]/7: the class an elaborated-type-specifier declares
 * in scope (a namespace or a block), incomplete until a class-specifier
 * defines it.  [basic.scope.hiding]/2: a variable or function of the name
 * declared in the scope hides it.
 */
sema::Class SemanticAnalysis::declare_class(sema::Scope scope, uint32_t name,
                                            bool is_union, TokenIndex class_key)
{
    const sema::Class c = new_class(name, scope);
    /* [basic.link]/4: a named class of namespace scope has its namespace's
       linkage; [basic.link]/8: one of a block scope none */
    if (is_namespace(declared_or_none(scope))) {
        entity_table[c].linkage_of_name = Entity::Linkage::External;
        if (scope.within_unnamed_namespace())
            entity_table[c].linkage_of_name = Entity::Linkage::Internal;
    } else if (scope.class_scope()) {
        entity_table[c].linkage_of_name = entity_table[scope].linkage_of_name;
    }
    entity_table[c].union_ = is_union;
    /* (Microsoft ABI) a class only declared is named by its class-key */
    if (class_key)
        entity_table.set(entity_table[c], &EntityDetails::class_key, class_key);
    entity_table[c].type = QualifiedType::make(
        type_table.of_entity(Type::Kind::ClassType, c), cv_none);
    entity_table.add_declaration(c, current_declaration);
    Optional<sema::Declared> hider = find_declared(scope, name);
    if (hider)
        entity_table.set(entity_table[hider], &EntityDetails::hidden_type, c);
    else
        entity_table.bind(scope, name, c);
    return c;
}

/*
 * [dcl.init.aggr]/1: "An aggregate is an array or a class ([class]) with
 * (1.1) no user-declared or inherited constructors ([class.ctor]), (1.2) no
 * private or protected direct non-static data members ([class.access]),
 * (1.3) no virtual functions ([class.virtual]), and (1.4) no virtual,
 * private, or protected base classes ([class.mi])."  The classes analysis
 * has have no virtual function or virtual base.  [dcl.init.aggr]/2: "The
 * elements of an aggregate are: ... for a class, the direct base classes
 * in declaration order, followed by the direct non-static data members";
 * an empty base, which is no field, is an element all the same
 * (aggregate_elements).
 */
bool SemanticAnalysis::is_aggregate(sema::Class c) const
{
    Optional<sema::Class> cls = c.if_declared();
    if (!cls)
        return false;
    const Entity &x = entity_table[c];
    const ImplementationDefinedBehavior &b = tokens.files.behavior;
    /* /1.3: "no virtual functions" */
    if (cls->dynamic())
        return false;
    /* [dcl.init.aggr]/1.1: "no user-declared or inherited constructors"
       (C++20); "no user-provided, explicit, or inherited constructors"
       before, where X() = default and = delete are not user-provided
       ([dcl.fct.def.default]/5) */
    if (x.details().constructor_template || x.details().constructor_templates ||
        x.inherits_constructors)
        return false;
    OwnedArray<sema::Function> constructors;
    every_constructor(c, constructors);
    for (sema::Function constructor : constructors) {
        const Entity &f = entity_table[constructor];
        if (f.implicit && !f.defaulted)
            continue;
        if (b.has(LanguageFeature::AggregatesWithoutUserDeclaredConstructors) ||
            f.explicit_ || (!f.implicit && !f.deleted))
            return false;
    }
    /* [dcl.init.aggr]/1.4: "no virtual, private, or protected base
       classes" (C++17); "no base classes" before */
    if (x.details().base_count && !b.has(LanguageFeature::AggregatesWithBases))
        return false;
    for (sema::Base base_index : c.bases()) {
        if (base_index.is_virtual() || base_index.access() != Access::Public)
            return false;
    }
    /* (a base's access is the base-specifier's, checked above) */
    for (sema::Field field : cls->data_members()) {
        if (field.access() != Access::Public)
            return false;
        /* C++11's [dcl.init.aggr]/1: "no brace-or-equal-initializers for
           non-static data members" */
        if (field.has_default_initializer() &&
            !b.has(LanguageFeature::AggregatesWithDefaultMemberInitializers))
            return false;
    }
    return true;
}

/* the class of the member function whose body is analysed */
Optional<sema::Class> SemanticAnalysis::current_class() const
{
    if (!function_state.active || !function_state.function)
        return function_state.this_class;
    /* [expr.prim.lambda.closure]/12: "The lambda-expression's
       compound-statement yields the function-body of the function call
       operator, but for purposes of name lookup, determining the type and
       value of this and transforming id-expressions referring to
       non-static class members into class member access expressions using
       (*this), the compound-statement is considered in the context of the
       lambda-expression." */
    Optional<sema::Function> f = function_state.function;
    Optional<sema::Class> in_class;
    for (size_t i = lambdas.size(); i-- > 0;)
        if (lambdas[i].call == f) {
            f = lambdas[i].enclosing_function;
            in_class = lambdas[i].enclosing_class;
        }
    if (!f)
        return in_class;
    sema::Scope c = f->enclosing();
    /* an enclosing lambda no longer on the stack (a generic lambda's body
       instantiated after its enclosing lambda's): its closure type is
       in the function its lambda-expression is in, whose class is the
       one this names */
    for (unsigned guard = 0; f != function_state.function && guard < 64 &&
                             c.class_scope() && c.to_class().is_lambda();
         guard++) {
        sema::Scope g = c.parent();
        while (!g.is_global() && g.entity().kind != Entity::Kind::Function &&
               !g.class_scope() && !g.namespace_scope())
            g = g.parent();
        if (g.is_global() || g.entity().kind != Entity::Kind::Function)
            return in_class;
        c = function_of(g.index()).enclosing();
    }
    if (c.class_scope())
        return c.as_class();
    return {};
}

/*
 * [class.access]/1: "A member of a class can be (1.1) private; that is,
 * its name can be used only by members and friends of the class in which
 * it is declared. (1.2) protected; that is, its name can be used only by
 * members and friends of the class in which it is declared, by classes
 * derived from that class, and by their friends (see [class.protected]).
 * (1.3) public; that is, its name can be used anywhere without access
 * restriction."  [class.protected]/1: a protected non-static member named
 * in a member of a derived class D is accessed "through a pointer to,
 * reference to, or object of the class D itself (or any class derived
 * from D)": object_class, the class of the object expression (0: *this).
 * [class.friend]/2: "Declaring a class to be a friend implies that private
 * and protected members of the class granting friendship can be named in the
 * base-specifiers and member declarations of the befriended class."
 */
/* [temp.res]/6, [temp.dep]/3: in a member of a class with a dependent
   base, or of a member of a class template's specialization (which may be
   the current instantiation, A<int> in A<T>), what may be accessed
   depends on the arguments, so clang checks it at the instantiation: an
   access error there is the instantiation's (argument_named) */
bool SemanticAnalysis::accessible(sema::Declared member,
                                  Optional<sema::Class> object_class) const
{
    if (accessible_here(member, object_class))
        return true;
    if (!instantiation_depth)
        return false;
    const sema::Scope naming = member.enclosing();
    if ((entity_table[naming].kind == Entity::Kind::ClassType &&
         entity_table[naming].instantiation) ||
        (object_class && object_class->instantiated()))
        argument_named = true;
    for (sema::Scope k = scope_of(current_class()); !k.is_global();
         k = k.parent()) {
        const Entity &c = entity_table[k];
        if (c.kind != Entity::Kind::ClassType)
            break;
        const auto walked_class = class_of(k.index());
        for (sema::Base base_index : walked_class.bases())
            if (base_index.dependent())
                argument_named = true;
    }
    return false;
}

bool SemanticAnalysis::accessible_here(sema::Declared member,
                                       Optional<sema::Class> object_class) const
{
    /* [namespace.udecl]/19: "A using-declarator that names a constructor
       does not create a synonym; instead, the additional constructors are
       accessible if they would be accessible when used to construct an
       object of the corresponding base class, and the accessibility of
       the using-declaration itself is ignored" (clang's EnumType, whose
       TagType constructor is protected for its friend ASTContext) */
    const Optional<sema::Declared> inherited =
        declared_or_none(entity_table[member].details().inherited_constructor);
    if (inherited && *inherited != member)
        return accessible_here(*inherited, object_class);
    const Entity &x = entity_table[member];
    Access access = x.access;
    sema::Scope naming_class = member.enclosing();
    /* [namespace.udecl]/19: a synonym created by a member using-declaration
       has the accessibility of the using-declaration in the naming class */
    if (object_class && object_class->scope() != naming_class) {
        Access ua = Access::Public;
        if (entity_table.bound_by_using_access(object_class->index(), x.name,
                                               ua)) {
            access = ua;
            naming_class = object_class->scope();
        }
    }
    if (access == Access::Public)
        return true;
    if (unrelated_access_context)
        return false;
    if (qualifier_unresolved)
        return true;
    /* [impl.clang] a class whose access clang does not check (access_unchecked) */
    const Entity &k = entity_table[naming_class];
    if (k.kind == Entity::Kind::ClassType &&
        (k.access_unchecked ||
         (k.instantiation &&
          entity_table[specialized_template(naming_class.index())]
              .access_unchecked)))
        return true;
    /* [temp.spec]/6: "The usual access checking rules do not apply
       to names in a declaration of an explicit instantiation or explicit
       specialization, with the exception of names appearing in a function
       body, default argument, base-clause, member-specification,
       enumerator-list, or static data member or variable template
       initializer." */
    if (explicit_declaration_names && !function_state.active)
        return true;
    /* the classes the name is used in a member of: the class of the
       function analysed, the class whose member-specification is
       analysed, the class of a static data member's definition
       ([class.static.data]/2: its initializer "is in the scope of its
       class"), and the classes around each of them: [class.access.nest]/1
       "A nested class is a member and as such has the same access rights
       as any other member."; [class.local]/1 a local class "has the same
       access to names outside the function as does the enclosing
       function" */
    /* the use is in a member of class k */
    auto as_member_of = [&](sema::Class member_class) -> bool {
        if (member_class.scope() == naming_class)
            return true;
        if (access != Access::Protected)
            return false;
        bool ambiguous = false;
        if (!base_step(member_class, class_of(naming_class.index()), ambiguous))
            return false;
        /* (an implicit special member's subobject is one of its own class) */
        if (!object_class || !x.nonstatic_member || special_member_of_base ||
            *object_class == member_class)
            return true;
        return static_cast<bool>(
            base_step(object_class, member_class, ambiguous));
    };
    /* [class.friend]/2, [class.access]/6: the template-head of a friend
       class template belongs to the befriended entity */
    if (friend_head.name)
        for (const FriendRecord &f : friends)
            if ((friend_names_class(f, friend_head.scope.value(),
                                    friend_head.name) ||
                 friend_names(
                     f, friend_head.scope.value().bound(friend_head.name)) ||
                 /* [impl.clang] and a friend class of the template's name
                    in another class's scope, which clang takes it to maybe
                    be (a friend of a namespace's is that entity only) */
                 (f.befriended &&
                  entity_table[f.befriended].kind == Entity::Kind::ClassType &&
                  entity_table[f.befriended].name == friend_head.name &&
                  entity_table[entity_table[f.befriended].enclosing].kind ==
                      Entity::Kind::ClassType)) &&
                as_member_of(f.granting))
                return true;
    /* [class.access]/6: so do the types of a friend function's declaration
       outside the class */
    if (friend_function_head.name && !function_state.active)
        for (const FriendRecord &f : friends) {
            /* ([temp.friend]/1: a function template's, by its entity) */
            Optional<sema::Declared> named = f.befriended;
            if (!named)
                named = f.template_entity;
            /* (one not declared before is recorded by its name) */
            if (!named) {
                if (friend_names_class(f, friend_function_head.scope.value(),
                                       friend_function_head.name) &&
                    as_member_of(f.granting))
                    return true;
                continue;
            }
            const Entity &function = entity_table[*named];
            /* [impl.clang] (a friend function that is no template is not
               the template declared: its head's private names are errors) */
            if ((function.kind == Entity::Kind::TemplateEntity ||
                 (function.kind == Entity::Kind::Function &&
                  !friend_function_head.template_head)) &&
                function.name == friend_function_head.name &&
                function.enclosing == friend_function_head.scope &&
                as_member_of(f.granting))
                return true;
        }
    /* (a default argument is checked in its function's declaration:
       [class.access]/8, a friend function's has the friend's access) */
    for (sema::Scope start : access_start_scopes(true)) {
        for (sema::Scope here = start; !here.namespace_scope();
             here = here.parent()) {
            /* [class.access]/1: a friend of the class (or, for a
               protected member, of a class derived from it) */
            if (friend_naming(here, as_member_of))
                return true;
            if (entity_table[here].kind != Entity::Kind::ClassType)
                continue;
            if (as_member_of(class_of(here.index())))
                return true;
        }
    }
    /* [class.friend]/6: "A function can be defined in a friend declaration
       of a class if ... Such a function is implicitly an inline function
       and is in the (lexical) scope of the class": the body of an
       instantiated friend function template has the access of the class
       that declares it [impl.clang] */
    if (function_state.active) {
        uint32_t i =
            entity_table[function_state.function].instantiation.number();
        if (i) {
            const Optional<sema::Declared> t =
                instantiations[InstantiationRef::from_number(i)]
                    .template_entity;
            for (const FunctionTemplate &f : function_templates)
                if (f.entity == index_of(t) && f.friend_class) {
                    for (sema::Scope here = f.friend_class->scope();
                         !here.namespace_scope(); here = here.parent()) {
                        if (friend_naming(here, as_member_of))
                            return true;
                        if (here.class_scope() &&
                            as_member_of(class_of(here.index())))
                            return true;
                    }
                    break;
                }
        }
    }
    /* [class.access.base]/5: named in class r.c, which a using-declaration
       made it a member of with that declaration's access
       ([namespace.udecl]/19) */
    for (const UsingAccess &r : using_accesses) {
        bool ambiguous = false;
        if (r.member != member || !object_class ||
            (object_class->index() != r.c &&
             !base_step(object_class, r.c, ambiguous)))
            continue;
        const Optional<sema::Class> here = current_class();
        /* (a public one needs r.c a public base of the class it is named in:
           a private base hides it, [class.access.base]/4) */
        if ((r.access == Access::Public &&
             (object_class->index() == r.c ||
              access_as_member_of(object_class.value(), r.c, Access::Public,
                                  0) == Access::Public)) ||
            (here && (here->index() == r.c || base_step(here, r.c, ambiguous))))
            return true;
    }
    return false;
}

/*
 * [class.access.base]/5: "A member m is accessible at the point R when
 * named in class N if (5.1) m as a member of N is public, or (5.2) m as a
 * member of N is private, and R occurs in a member or friend of class N,
 * or (5.3) m as a member of N is protected, and R occurs in a member or
 * friend of class N, or in a member of a class P derived from N, where m
 * as a member of P is public, private, or protected, or (5.4) there exists
 * a base class B of N that is accessible at R, and m is accessible at R
 * when named in class B."  m is a member of class declared with access
 * access; [class.access.base]/4: B is accessible at R when an invented
 * public member of B, as a member of N, would be.
 */
bool SemanticAnalysis::accessible_named_in(sema::Class naming,
                                           sema::Class declared,
                                           Access access) const
{
    /* [temp.spec]/6 and [impl.clang] the classes clang does not check, as
       accessible_here */
    if (explicit_declaration_names && !function_state.active)
        return true;
    const Entity &k = entity_table[declared];
    if (k.access_unchecked ||
        (k.instantiation &&
         entity_table[specialized_template(declared)].access_unchecked))
        return true;
    if (accessible_at_here(naming,
                           access_as_member_of(naming, declared, access)))
        return true;
    if (naming == declared)
        return false;
    for (sema::Base base_index : naming.bases()) {
        const sema::Class of = class_of(base_index.type());
        bool ambiguous = false;
        if (of != declared && !base_step(of, declared, ambiguous))
            continue;
        if (accessible_at_here(naming, base_index.access()) &&
            accessible_named_in(of, declared, access))
            return true;
    }
    return false;
}

/* [class.access.base]/1: the access of a member of class declared (access
   access there) as a member of its derived class naming, by the most
   accessible path ([class.paths]/1); inaccessible when it is not one
   ("private members of the base class remain inaccessible") */
Access SemanticAnalysis::access_as_member_of(sema::Class naming,
                                             sema::Class declared,
                                             Access access, uint32_t name) const
{
    if (naming == declared)
        return access;
    Access best = Access::Inaccessible;
    for (sema::Base base_index : naming.bases()) {
        const sema::Class of = class_of(base_index.type());
        bool ambiguous = false;
        if (of != declared && !base_step(of, declared, ambiguous))
            continue;
        Access inner = Access::Inaccessible;
        Access by_using = Access::Public;
        /* [namespace.udecl]/19: a using-declaration in a class between
           makes the member that class's own, with the access written */
        if (name && of != declared &&
            entity_table.bound_by_using_access(of, name, by_using))
            inner = by_using;
        else
            inner = access_as_member_of(of, declared, access, name);
        /* "If a class is declared to be a base class for another class
           using the public access specifier, the public members of the
           base class are accessible as public members of the derived class
           and protected members of the base class are accessible as
           protected members of the derived class"; protected: "as
           protected members"; private: "as private members" */
        Access through = Access::Inaccessible;
        if (inner < Access::Private)
            through = inner;
        if (inner < Access::Private && base_index.access() > inner)
            through = base_index.access();
        common::keep_min(best, through);
    }
    return best;
}

/* whether a friend of a class between naming and declared, one whose
   using-declaration of name gives the member its access, is here
   ([class.friend]/2: its friendship is the member's own to grant) */
bool SemanticAnalysis::friend_of_using_class(sema::Class naming,
                                             sema::Class declared,
                                             uint32_t name) const
{
    for (sema::Base base_index : naming.bases()) {
        const sema::Class of = base_index.cls();
        bool ambiguous = false;
        if (of == declared || !base_step(of, declared, ambiguous))
            continue;
        Access by_using = Access::Public;
        if (entity_table.bound_by_using_access(of, name, by_using) &&
            in_friend_of(of))
            return true;
        if (friend_of_using_class(of, declared, name))
            return true;
    }
    return false;
}

/* [class.access.base]/5.1-5.3: whether a member with access access as a
   member of class naming (possibly inaccessible) can be named here */
/* [class.access.base]/6: member, a public member of a base class of
   object_class, named through an object of object_class: it is
   accessible when named in
   object_class ([class.access.base]/5: a member public in its base is
   private or protected in a class that inherits it so), and
   [class.protected]/1: one that is protected there, a non-static one, is
   accessed by a member or friend of a class derived from object_class
   only through an object of that class */
bool SemanticAnalysis::accessible_through(
    sema::Declared member, Optional<sema::Class> object_class) const
{
    const Entity &x = entity_table[member];
    bool ambiguous = false;
    /* (a member protected or private in its own class: accessible's; a
       conversion function, found by its type: the candidates') */
    if (x.access != Access::Public || !object_class || x.conversion_function ||
        object_class->index() == x.enclosing ||
        entity_table[x.enclosing].kind != Entity::Kind::ClassType ||
        !object_class->declared() ||
        !base_step(object_class, x.enclosing.to_class(), ambiguous))
        return true;
    Access by_using = Access::Public;
    if (entity_table.bound_by_using_access(object_class->index(), x.name,
                                           by_using))
        return true;
    Access as = access_as_member_of(object_class.value(),
                                    x.enclosing.to_class(), x.access, x.name);
    if (as == Access::Public)
        return true;
    if (!accessible_named_in(object_class.value(), x.enclosing.to_class(),
                             x.access))
        return false;
    if (as != Access::Protected || !x.nonstatic_member ||
        in_friend_of(object_class.value()) ||
        friend_of_using_class(object_class.value(), x.enclosing.to_class(),
                              x.name))
        return true;
    for (sema::Scope start : access_start_scopes(false))
        for (sema::Scope here = start; !here.namespace_scope();
             here = here.parent())
            if (entity_table[here].kind == Entity::Kind::ClassType &&
                ((object_class && here == object_class->index()) ||
                 base_step(object_class, here.to_class(), ambiguous)))
                return true;
    return false;
}

std::array<sema::Scope, 5>
SemanticAnalysis::access_start_scopes(bool default_argument) const
{
    const sema::Scope none = global_scope();
    std::array<sema::Scope, 5> starts = {none, scope_of(defining_class), none,
                                         none, none};
    if (function_state.active)
        starts[0] = scope_at(index_of(function_state.function));
    if (!current_scope.namespace_scope())
        starts[2] = current_scope;
    if (access_class)
        starts[3] = access_class.value();
    if (default_argument && default_argument_function)
        starts[4] = scope_at(index_of(default_argument_function));
    return starts;
}

} // namespace cplusplus

namespace cplusplus::sema
{

bool NameBinding::accessible_from(Optional<Class> naming,
                                  Optional<Scope> reachable_in) const
{
    const SemanticAnalysis &analysis = current_analysis();
    const Class bound_in = scope().to_class();
    const Class named_in = naming.value_or(bound_in);
    if (analysis.accessible_named_in(named_in, bound_in, access()))
        return true;
    /* [impl.clang] the access of the binding found first, the base class
       of another path that is accessible */
    return reachable_in && analysis.accessible_named_in(
                               named_in, reachable_in->to_class(), access());
}

} // namespace cplusplus::sema

namespace cplusplus
{

bool SemanticAnalysis::accessible_at_here(sema::Class naming,
                                          Access access) const
{
    if (access == Access::Public)
        return true;
    if (unrelated_access_context)
        return false;
    if (access == Access::Inaccessible)
        return false;
    if (in_friend_of(naming))
        return true;
    for (sema::Scope start : access_start_scopes(false))
        for (sema::Scope here = start; !here.namespace_scope();
             here = here.parent()) {
            if (entity_table[here].kind != Entity::Kind::ClassType)
                continue;
            if (here == naming)
                return true;
            bool ambiguous = false;
            if (access == Access::Protected &&
                base_step(here.as_class(), naming, ambiguous))
                return true;
        }
    return false;
}

/*
 * [temp.inst]/3: "the implicit instantiation of a class template
 * specialization causes the implicit instantiation of the declarations, but
 * not of the definitions ... of ... member classes", so a member class that
 * has a non-static data member of the specialization's own type (libc++'s
 * BigInt::Division { BigInt quotient; }) is complete only after the
 * specialization is: [class.mem]/15 would otherwise find the member's type
 * incomplete.  Such a member class is declared here (the name finds an
 * incomplete class, [class.mem]/1's declaration) and defined by
 * class_definition once the specialization is complete.
 */
bool SemanticAnalysis::nested_class_awaits(sema::Class c, SyntaxRef declaration,
                                           Access access)
{
    SyntaxRef only = sole_decl_specifier(declaration);
    if (!only || !only.is(SyntaxKind::ClassSpecifier))
        return false;
    auto head = only.class_specifier().class_head();
    if (!head || head.size() != 2 || !head.identifier())
        return false;
    StandardKeyword key = leading_keyword(head);
    if (!is_class_key(key))
        return false;
    uint32_t self = c.name();
    bool own_type = false;
    for (auto member :
         only.class_specifier().member_specification().elements()) {
        if (member.is_token())
            continue;
        TokenIndex first = member.first_token();
        if (tokens[first].kind != TokenKind::Identifier ||
            tokens.identifier(first) != self)
            continue;
        /* a data member: no ( before the first ; { or = */
        bool function = false;
        for (TokenIndex t = first; t < member.end_token(); t++) {
            if (tokens[t].kind != TokenKind::OperatorOrPunctuator)
                continue;
            PreprocessingOpOrPunc op = tokens[t].op_or_punc;
            if (op == PreprocessingOpOrPunc::LeftParenthesis)
                function = true;
            if (op == PreprocessingOpOrPunc::LeftParenthesis ||
                op == PreprocessingOpOrPunc::Semicolon ||
                op == PreprocessingOpOrPunc::LeftBrace ||
                op == PreprocessingOpOrPunc::Equal)
                break;
        }
        if (!function)
            own_type = true;
    }
    if (!own_type)
        return false;
    uint32_t name = tokens.identifier(head.identifier().token());
    if (entity_table.find(c, name))
        return false;
    const sema::Class e = new_class(name, c);
    entity_table[e].linkage_of_name = c.linkage_of_name();
    entity_table[e].type = QualifiedType::make(
        type_table.of_entity(Type::Kind::ClassType, e), cv_none);
    entity_table[e].union_ = key == StandardKeyword::Union;
    entity_table[e].access = access;
    entity_table.bind(c, name, e);
    return true;
}

/* ---- [class.mem] -------------------------------------------------------- */

/*
 * One member-declaration or function-definition of the member-specification
 * of class c, whose members declared before it have access `access` by
 * default.  The body of a member function defined here is analysed at the
 * end of the class (bodies).
 */
AnalysisResult
SemanticAnalysis::member_declaration(sema::Class c, MemberDeclaration m,
                                     Access access,
                                     OwnedArray<SyntaxRef> &bodies)
{
    return m.visit(Overloaded{
        [&](GnuExtensionDeclaration x) {
            /* [ext:gnu_extension_keyword]: __extension__ changes no
               meaning */
            for (SyntaxElement part : x.elements())
                if (part.is_node())
                    return member_declaration(c, part, access, bodies);
            return not_supported(x);
        },
        [&](EmptyDeclaration) { return AnalysisResult::WellFormed; },
        [&](UsingDeclaration u) {
            /* [namespace.udecl]/2: a using-declaration is a
               member-declaration */
            declaration_access = access;
            AnalysisResult r = using_declaration(u);
            declaration_access = Access::Public;
            return r;
        },
        [&](UsingEnumDeclaration u) {
            /* [enum.udecl]/3: it "adds the enumerators of the named
               enumeration as members to the scope", with the member
               access in force */
            declaration_access = access;
            AnalysisResult r = using_enum_declaration(u, c);
            declaration_access = Access::Public;
            return r;
        },
        [&](AliasDeclaration a) {
            /* [dcl.typedef]/2: "A typedef-name can also be introduced by
               an alias-declaration", a member-declaration ([class.mem]/1) */
            Analysed<TypedefMeaning> alias = alias_type(a, true);
            if (AnalysisResult r = alias.result();
                r != AnalysisResult::WellFormed) {
                /* a member alias not analysed still declares its name: a
                   later use in the class finds that, not a name of an
                   enclosing class or its bases (LLVM's
                   SDNode::use_iterator::value_type before value_type *) */
                uint32_t name = tokens.identifier(a.identifier().token());
                if (r == AnalysisResult::Unsupported && name &&
                    !c.scope().bound(name)) {
                    const sema::DeclaredDeclaration held =
                        new_held_name(name, c.scope());
                    held.bind_in(c.scope());
                    note_held(held);
                }
                return r;
            }
            return member_typedef(c, a, alias.value(), access);
        },
        [&](TemplateDeclaration t) {
            ScopedValue outer(in_member_declaration, true);
            return member_template_declaration(c, t, access);
        },
        [&](ExplicitSpecialization s) {
            /* [temp.expl.spec]/2 (CWG727): an explicit specialization of a
               member template in the class's own scope */
            return explicit_specialization(s);
        },
        [&](StaticAssertDeclaration s) {
            /* [class.mem]/1: a member-declaration */
            return static_assert_declaration(s);
        },
        [&](FunctionDefinition f) {
            ScopedValue outer(in_member_declaration, true);
            return member_declaration_with_specifiers(c, f, access, bodies);
        },
        [&](MemberSimpleDeclaration d) {
            ScopedValue outer(in_member_declaration, true);
            return member_declaration_with_specifiers(c, d, access, bodies);
        },
        [&](OpaqueEnumDeclaration e) {
            /* [class.mem]/1: an opaque-enum-declaration is a
               member-declaration */
            declaration_access = access;
            TypeIndex type = 0;
            AnalysisResult r = enum_specifier(e, type);
            declaration_access = Access::Public;
            return r;
        },
        [&](MemberDeclaration other) {
            AnalysisResult refused = not_supported(other);
            last_unsupported_detail(syntax_kind_name(other.kind()),
                                    strlen(syntax_kind_name(other.kind())));
            return refused;
        }});
}

bool SemanticAnalysis::constraint_unsatisfied_now(sema::Function f)
{
    if (!entity_table[f].constraint_pending)
        return entity_table[f].constraint_unsatisfied;
    entity_table[f].constraint_pending = false;
    SyntaxElement clause(entity_table[f].details().trailing_constraint);
    if (!clause)
        return false;
    SyntaxElement constraint = clause.requires_clause().clause().constraint();
    const sema::Class c = (f.enclosing()).to_class();
    ScopedValue<sema::Scope> scope(current_scope, c);
    ScopedValue<QualifiedType> self(declarator_this, declarator_this);
    declarator_this =
        QualifiedType::make(type_table.pointer_to(QualifiedType::make(
                                c.type().unqualified(), cv_none)),
                            cv_none);
    bool satisfied = true;
    if (constraint_satisfied(constraint, c, TokenIndex{}, satisfied) !=
        AnalysisResult::WellFormed)
        satisfied = true;
    entity_table[f].constraint_unsatisfied = !satisfied;
    if (satisfied) {
        /* its exception specification, left for now (member_noexcept_specifiers) */
        OwnedArray<PendingNoexcept> keep;
        for (const PendingNoexcept &p : lazy_noexcepts) {
            if (p.function == f)
                pending_noexcepts.append(p);
            else
                keep.append(p);
        }
        lazy_noexcepts.clear();
        for (const PendingNoexcept &p : keep)
            lazy_noexcepts.append(p);
        (void)member_noexcept_specifiers(c);
    }
    return !satisfied;
}

/*
 * A member-declaration that is a simple declaration or a
 * function-definition, with the decl-specifier-seq and the declarators it
 * has: a constructor, a destructor, a conversion function, a friend, or a
 * member of any other kind.
 */
AnalysisResult SemanticAnalysis::member_declaration_with_specifiers(
    sema::Class c, SyntaxRef node, Access access, OwnedArray<SyntaxRef> &bodies)
{
    /* [ext:gnu_attributes] before it all (libc++'s _LIBCPP_HIDE_FROM_ABI
       friend ...) */
    if (node.is(SyntaxKind::FunctionDefinition))
        defaulted_or_deleted_extension(node.function_definition());
    uint32_t leading = leading_gnu_attributes(node);
    SyntaxElement leading_specifiers = first_element(node.elements(leading));
    if (leading_specifiers &&
        leading_specifiers.is(SyntaxKind::DeclSpecifierSeq))
        for (auto x : leading_specifiers.elements())
            if (x.is(StandardKeyword::Friend))
                return friend_declaration(c, node, bodies);

    /* [dcl.fct]/18: an abbreviated member function template */
    if (node.is(SyntaxKind::FunctionDefinition,
                SyntaxKind::MemberDeclaration) &&
        abbreviated_function(node)) {
        sema::Scope top = c.enclosing();
        while (!top.is_global() &&
               entity_table[top].kind == Entity::Kind::ClassType)
            top = top.parent();
        if (top.namespace_scope())
            return member_function_template(c, node, node, access);
    }
    if (SyntaxRef id = conversion_function_id_of(node))
        return conversion_function_member(c, node, id, access, bodies);

    /* a constructor or destructor: no decl-specifier-seq, or one of
       function-specifiers alone ([class.ctor]/1: "Each decl-specifier in
       the decl-specifier-seq of a constructor declaration (if any) shall
       be friend, inline, constexpr, or an explicit-specifier") */
    /* [ext:gnu_attributes] before it all (special_member_declarator takes
       them) */
    uint32_t lead = leading_gnu_attributes(node);
    /* [dcl.align]/1, [dcl.attr.grammar]/4: alignas before the
       decl-specifier-seq appertains to the member declared; the largest
       raises its alignment, as GCC's aligned does ([dcl.align]/5: never
       lowers it).  Not on a constructor or destructor: no rule yet. */
    uint64_t member_alignment = 0;
    uint32_t alignas_count = 0;
    OwnedArray<SyntaxRef> alignments;
    for (SyntaxElement a : node.elements(lead)) {
        if (a.is(SyntaxKind::AlignmentSpecifier)) {
            alignments.append(a);
        } else if (a.is(SyntaxKind::AttributeSpecifierSeq)) {
            bool only = true;
            for (auto k : a.elements())
                only = only && (k.is(SyntaxKind::AlignmentSpecifier) ||
                                attributes_without_effect(k) ||
                                gnu_attributes_without_effect(k));
            if (!only)
                break;
            for (auto k : a.elements())
                if (k.is(SyntaxKind::AlignmentSpecifier))
                    alignments.append(k);
        } else {
            break;
        }
        alignas_count++;
    }
    for (SyntaxRef each : alignments) {
        uint64_t alignment = 0;
        VTRY(r, alignment_specifier(each, alignment));
        common::keep_max(member_alignment, alignment);
    }
    lead += alignas_count;
    bool constexpr_specified = false, virtual_specified = false,
         explicit_specified = false, inline_specified = false;
    /* [class.mem]/1: member-declarator: declarator virt-specifier-seq_opt;
       a destructor's ([class.virtual]/4, /5): the declarator, its
       virt-specifiers in override_ and final_ */
    bool override_ = false, final_ = false, pure_ = false;
    auto special = [&](SyntaxElement d) {
        if (!d.is(SyntaxKind::MemberDeclarator) || d.size() < 2)
            return d;
        SyntaxElement declarator;
        bool o = false, f = false, p = false;
        for (auto child : d.elements()) {
            if (!declarator) {
                if (!child.is(SyntaxKind::NoptrDeclarator))
                    return d;
                SyntaxElement id = first_element(child.elements());
                if (!id || !id.is(SyntaxKind::UnqualifiedId))
                    return d;
                declarator = child;
            } else if (!p && child.is(SyntaxKind::PureSpecifier)) {
                p = true;
            } else if (p || !virt_specifier(child, o, f)) {
                return d;
            }
        }
        override_ = o;
        final_ = f;
        pure_ = p;
        return declarator;
    };
    SyntaxElement specifiers = first_element(node.elements(lead));
    if (specifiers && !specifiers.is(SyntaxKind::DeclSpecifierSeq))
        specifiers = {};
    uint32_t declarator_at = lead;
    if (specifiers)
        declarator_at++;
    MemberTail member = member_tail(node, declarator_at);
    bool special_specifiers =
        !alignas_count && specifiers && member.declarator &&
        function_specifiers_only(specifiers, constexpr_specified,
                                 virtual_specified, explicit_specified,
                                 inline_specified) &&
        declares_special_member(c, special(member.declarator));
    if (!specifiers || special_specifiers) {
        /* [class.mem]/12: "The decl-specifier-seq may be omitted in
           constructor, destructor, and conversion function declarations
           only" */
        if (!member.declarator ||
            !declares_special_member(c, special(member.declarator))) {
            /* a conversion function ([class.conv.fct]) has no rules yet:
               reported at its conversion-function-id */
            if (SyntaxRef id = conversion_function_id_of(node))
                return not_supported_because(id, "class.conv.fct",
                                             "a conversion function without a "
                                             "decl-specifier-seq in this form");
            /* no special member begins with a ptr-operator or ~ and is
               left here; one led by an attribute or a parenthesis may be
               one not recognised.  [diff.cpp03], C++11: no access
               declaration (N::name;) */
            auto punctuator = [&](TokenIndex t) {
                if (tokens[t].kind != TokenKind::OperatorOrPunctuator)
                    return PreprocessingOpOrPunc::Semicolon;
                return preprocessing_op_or_punc_primary(tokens[t].op_or_punc);
            };
            TokenIndex first = node.first_token();
            PreprocessingOpOrPunc led = punctuator(first);
            bool broken = led == PreprocessingOpOrPunc::Star ||
                          led == PreprocessingOpOrPunc::Ampersand ||
                          led == PreprocessingOpOrPunc::AmpersandAmpersand ||
                          led == PreprocessingOpOrPunc::Tilde;
            if (!broken && tokens[first].kind == TokenKind::Identifier &&
                punctuator(first + 1) == PreprocessingOpOrPunc::ColonColon)
                broken = tokens.files.behavior.edition >=
                         StandardEdition::Cplusplus11;
            if (broken)
                return ill_formed(node,
                                  "a declaration without decl-specifiers that "
                                  "is no constructor, destructor or "
                                  "conversion function",
                                  "class.ctor");
            return not_supported_because(
                node, "class.ctor",
                "a declaration without decl-specifiers that is no recognised "
                "special member");
        }
        if (node.is(SyntaxKind::MemberDeclaration) && !member.virt_count &&
            member.constrained() &&
            member.last.is(PreprocessingOpOrPunc::Semicolon) &&
            templated_class(c) && !argument_being_defined(c)) {
            /* [temp.constr.decl]/3.3: a special member declared only, whose
               requires-clause the specialization satisfies or not; one not
               satisfied is declared, so that no other is implicitly
               declared, and never viable ([over.match.viable]/3) */
            bool satisfied = true;
            {
                ScopedValue<QualifiedType> self(declarator_this,
                                                declarator_this);
                declarator_this = QualifiedType::make(
                    type_table.pointer_to(
                        QualifiedType::make(c.type().unqualified(), cv_none)),
                    cv_none);
                VTRY(cr,
                     member_declarator_constraint(c, node, member.declarator,
                                                  member.next, satisfied));
            }
            const Optional<sema::Function> prior = destructor_of(c);
            last_declared = {};
            VTRY(r, special_member_declarator(
                        c, node, special(member.declarator), access, false,
                        constexpr_specified, virtual_specified,
                        explicit_specified, inline_specified));
            if (!last_declared)
                return r;
            if (!satisfied)
                entity_table[last_declared].constraint_unsatisfied = true;
            else
                VTRY_SET(r, unordered_constraints(c, node,
                                                  last_declared_function()));
            if (prior && destructor_of(c) != prior)
                return select_destructor(c, node, prior.value(),
                                         last_declared_function());
            return r;
        }
        if (node.is(SyntaxKind::MemberDeclaration)) {
            if (member.virt_count || member.after != 1 ||
                !member.last.is(PreprocessingOpOrPunc::Semicolon))
                /* = default, = delete, a pure-specifier */
                return not_supported_because(
                    node, "dcl.fct.def",
                    "a special member declaration with more than a semicolon "
                    "after the declarator");
            virt_override = override_;
            virt_final = final_;
            virt_pure = pure_;
            const Optional<sema::Function> prior = destructor_of(c);
            AnalysisResult r = special_member_declarator(
                c, node, special(member.declarator), access, false,
                constexpr_specified, virtual_specified, explicit_specified,
                inline_specified);
            virt_override = virt_final = virt_pure = false;
            if (r == AnalysisResult::WellFormed && prior &&
                destructor_of(c) != prior)
                return select_destructor(c, node, prior.value(),
                                         last_declared_function());
            return r;
        }
        override_ = override_ || member.override_;
        final_ = final_ || member.final_;
        auto body = node.function_definition().function_body();
        bool constrained = member.constrained();
        if ((!constrained && member.after != 1) || !body)
            return not_supported_because(node, "dcl.fct.def.general",
                                         "a special member definition with "
                                         "unhandled parts");
        bool satisfied = true;
        if (constrained) {
            if (!templated_class(c))
                return untemplated_requires_clause(
                    node, c,
                    "a requires-clause on a special member outside a "
                    "template specialization");
            /* ([expr.prim.this]/2: as for an ordinary member below) */
            ScopedValue<QualifiedType> self(declarator_this, declarator_this);
            declarator_this =
                QualifiedType::make(type_table.pointer_to(QualifiedType::make(
                                        c.type().unqualified(), cv_none)),
                                    cv_none);
            VTRY(r, constraint_satisfied(member.constraint(), current_scope,
                                         lookup_horizon, satisfied));
        }
        const Optional<sema::Function> prior = destructor_of(c);
        const bool plain = !body.defaulted() && !body.deleted();
        AnalysisResult r = AnalysisResult::WellFormed;
        if (satisfied && !plain)
            /* = default, = delete: no user-provided function
               ([dcl.fct.def.default]/5), which the layout ([abi:pod]) and
               triviality need to know before the class is complete */
            r = defaulted_or_deleted_special_member(
                c, node, special(member.declarator), member.last, access,
                constexpr_specified, virtual_specified || override_ || final_,
                explicit_specified);
        else
            /* ([temp.constr.constr], [over.match.viable]/3: one not satisfied
               is declared, so that no other is implicitly declared, and never
               viable) */
            r = special_member_declarator(
                c, node, special(member.declarator), access, plain,
                constexpr_specified, virtual_specified || override_ || final_,
                explicit_specified, inline_specified);
        if (r != AnalysisResult::WellFormed)
            return r;
        if (!satisfied)
            entity_table[last_declared].constraint_unsatisfied = true;
        else if (plain)
            bodies.append(node);
        if (prior && destructor_of(c) != prior)
            return select_destructor(c, node, prior.value(),
                                     last_declared_function());
        return r;
    }
    /* [ext:gnu_attributes] before the decl-specifier-seq: what follows
       them is the declaration */
    SyntaxElement first = specifiers;
    uint32_t count = node.size() - lead;
    Specified s;
    declaration_access = access;
    /* [basic.scope.pdecl]/7.1: class-key identifier ; declares a nested
       class */
    sole_elaborated = 0;
    if (node.is(SyntaxKind::MemberDeclaration) && count == 2 &&
        member.declarator.is(PreprocessingOpOrPunc::Semicolon) &&
        first.size() == 1)
        for (SyntaxElement only : first.elements())
            if (only.is(SyntaxKind::ElaboratedTypeSpecifier))
                sole_elaborated = only;
    AnalysisResult r = AnalysisResult::WellFormed;
    {
        ScopedValue virtual_(virtual_allowed, true);
        ScopedValue mutable_(mutable_allowed, true);
        placeholder_allowed = true;
        /* [temp.inst]/2: a member function declaration can name an
       incomplete specialization as its return type. */
        ScopedValue return_type(member_return_type, false);
        if (node.is(SyntaxKind::MemberDeclaration,
                    SyntaxKind::FunctionDefinition) &&
            count == 3) {
            SyntaxElement d = member.declarator;
            if (d.is(SyntaxKind::MemberDeclaratorList) && d.size() == 1)
                d = first_element(d.elements());
            if (DeclaratorParts(d).parameters())
                member_return_type = true;
        }
        /* [ext:clang_ext_vector_type] a member typedef's (member_typedef
           applies it) */
        s.ext_vector.allowed = true;
        r = decl_specifier_seq(first, s, false);
    }
    sole_elaborated = 0;
    declaration_access = Access::Public;
    uint32_t attributes = lead - alignas_count;
    for (SyntaxElement part : node.elements()) {
        if (!attributes-- || r != AnalysisResult::WellFormed)
            break;
        r = gnu_attribute_specifier(part, s);
    }
    /* the decl-specifier-seq's refusal, or an attribute's */
    if (r != AnalysisResult::WellFormed)
        return r;
    common::keep_max(s.aligned, member_alignment);
    return member_declarators(c, node, s, access, lead + 1, bodies);
}

/* [temp.pre]/8: class c is a specialization's or a member of one */
bool SemanticAnalysis::templated_class(sema::Class c) const
{
    for (Optional<sema::Class> at = c.if_declared(); at;
         at = at->enclosing().as_class())
        if (at->instantiated())
            return true;
    return false;
}

/*
 * Whether c and every class enclosing it are members of namespaces: none
 * is local to a function (which may be a template's specialization).
 */
bool SemanticAnalysis::namespace_scope_class(sema::Scope c) const
{
    sema::Scope at = c;
    while (at.class_scope())
        at = at.parent();
    return at.namespace_scope();
}

/*
 * [dcl.decl]/4: a requires-clause after the declarator of the member n of
 * class c, which is not templated: ill-formed when c is no member of a
 * template and not local to a function; inside a function not analysed.
 */
AnalysisResult SemanticAnalysis::untemplated_requires_clause(SyntaxRef n,
                                                             sema::Class c,
                                                             const char *what)
{
    if (namespace_scope_class(c))
        return ill_formed(n,
                          "a trailing requires-clause on a non-templated "
                          "function",
                          "dcl.decl");
    return not_supported_because(n, "temp.constr", what);
}

/*
 * [over.match.best]/2.7: members of one signature whose trailing
 * constraints are both satisfied are ordered by them; neither more
 * constrained than the other ([temp.constr.order]) is not analysed
 */
AnalysisResult SemanticAnalysis::unordered_constraints(sema::Class c,
                                                       SyntaxRef at,
                                                       sema::Function f)
{
    if (entity_table[f].kind != Entity::Kind::Function)
        return AnalysisResult::WellFormed;
    for (sema::Declared o : overloads_of(
             declared_or_none(entity_table[f].details().next_overload))) {
        if (entity_table[o].enclosing != c)
            break;
        if (entity_table[o].trailing_requires &&
            !entity_table[o].constraint_unsatisfied &&
            entity_table[o].same_qualifiers(entity_table[f]) &&
            same_parameters(type_table, entity_table[o].type.unqualified(),
                            f.type().unqualified()) &&
            !member_constraint_order(function_of(o.index()), f)) {
            /* (the first is taken, no use is called ambiguous) */
            entity_table[f].constraint_unsatisfied = true;
            return not_supported_because(
                at, "temp.constr.order",
                "members of one signature whose constraints are both "
                "satisfied");
        }
    }
    return AnalysisResult::WellFormed;
}

/*
 * [class.mem]/1: member-declarator: declarator requires-clause;
 * [temp.constr.decl]/3.3: whether the requires-clause clause of the member
 * function d, declared only in class c by n, is satisfied for the
 * specialization.  Out of member_declarators, whose frame every nested
 * instantiation pays.
 */
VNOINLINE AnalysisResult SemanticAnalysis::member_declarator_constraint(
    sema::Class c, SyntaxRef n, SyntaxElement d, SyntaxElement clause,
    bool &satisfied)
{
    if (!templated_class(c))
        return untemplated_requires_clause(
            n, c,
            "a requires-clause on a member function outside a "
            "template specialization");
    /* a constrained operator=: whether it is the class's copy or
       move assignment operator is not analysed */
    for (TokenIndex t = d.first_token(); t + 1 < d.end_token(); t++)
        if (syntax_parser.keyword_of(tokens[t]) == StandardKeyword::Operator &&
            tokens[t + 1].kind == TokenKind::OperatorOrPunctuator &&
            preprocessing_op_or_punc_primary(tokens[t + 1].op_or_punc) ==
                PreprocessingOpOrPunc::Equal)
            return not_supported_because(
                n, "temp.constr",
                "a constrained assignment operator declared only");
    /* a requires-expression, checked where the member is declared,
       not where it is used: not analysed */
    for (TokenIndex t = clause.first_token() + 1; t < clause.end_token(); t++)
        if (syntax_parser.keyword_of(tokens[t]) == StandardKeyword::Requires)
            return not_supported_because(
                n, "temp.constr",
                "a requires-expression in the requires-clause of a "
                "member declared only");
    return constraint_satisfied(clause.requires_clause().clause().constraint(),
                                current_scope, lookup_horizon, satisfied);
}

/*
 * The declarators of the member-declaration (or function-definition) n of
 * class c from node[first] on, after its decl-specifier-seq s.
 */
AnalysisResult SemanticAnalysis::member_declarators(
    sema::Class c, SyntaxRef n, const Specified &s, Access access,
    uint32_t first, OwnedArray<SyntaxRef> &bodies)
{
    AnalysisResult r = AnalysisResult::WellFormed;
    if (n.is(SyntaxKind::FunctionDefinition)) {
        /* [dcl.fct.def.general]/1: declarator virt-specifier-seq_opt
           function-body */
        MemberTail member = member_tail(n, first);
        auto body = n.function_definition().function_body();
        bool constrained = member.constrained();
        if ((!constrained && member.after != 1) || !body)
            return not_supported_because(n, "dcl.fct.def.general",
                                         "a member function definition with "
                                         "unhandled parts");
        bool satisfied = true;
        if (constrained) {
            if (!templated_class(c))
                return untemplated_requires_clause(
                    n, c,
                    "a requires-clause on a member function outside a "
                    "template specialization");
            /* [expr.prim.this]/2: this is usable in the trailing
               requires-clause of a non-static member function (libstdc++'s
               view_interface: requires requires { empty(_M_derived()); }) */
            ScopedValue<QualifiedType> self(declarator_this, declarator_this);
            declarator_this =
                QualifiedType::make(type_table.pointer_to(QualifiedType::make(
                                        c.type().unqualified(), cv_none)),
                                    cv_none);
            /* [temp.constr.decl]/3: checked where the function is used, so
               a class that names this one as its base (base<derived>) is
               complete then; a defaulted assignment operator's here, as
               which are eligible is asked at the end of this class */
            if (!defining_class_postponed || body.defaulted()) {
                VTRY(cr,
                     constraint_satisfied(member.constraint(), current_scope,
                                          lookup_horizon, satisfied));
            }
        }
        bool compared = false;
        bool unadorned = !member.virt_count;
        if (unadorned && body.defaulted() && !constrained) {
            ScopedValue<SyntaxRef> member_declaration(current_declaration, n);
            compared = defaulted_member_equality(c, member.declarator, s);
        }
        if (unadorned && body.defaulted() && !compared) {
            /* (one whose constraint is not satisfied is none) */
            if (!satisfied)
                return AnalysisResult::WellFormed;
            return defaulted_copy_assignment(c, n, member.declarator, s,
                                             access);
        }
        /* = delete: member_function_definition's deleted_definition */
        if (!body.deleted() && !body.plain() && !body.try_handlers() &&
            !compared && !(body.defaulted() && !satisfied))
            /* a ctor-initializer, a function-try-block, = default */
            return not_supported_because(
                n, "dcl.fct.def.general",
                "a member function body that is neither plain, deleted nor an "
                "accepted default");
        virt_override = member.override_;
        virt_final = member.final_;
        virt_pure = false;
        r = member_declarator(c, n, member.declarator, s, access, true);
        virt_override = virt_final = false;
        if (r == AnalysisResult::WellFormed) {
            /* ([class.spaceship]/3: a defaulted <=> declares a defaulted
               == where the class declares none) */
            if (compared && body.defaulted() && last_declared &&
                (entity_table[last_declared].name ==
                     operator_name(PreprocessingOpOrPunc::EqualEqual) ||
                 (entity_table[last_declared].name ==
                      operator_name(PreprocessingOpOrPunc::Spaceship) &&
                  !entity_table.find(
                      c, operator_name(PreprocessingOpOrPunc::EqualEqual)))))
                note_defaulted_equality(c, last_declared_function());
            entity_table[last_declared].constraint_unsatisfied = !satisfied;
            if (constrained && defining_class_postponed)
                entity_table[last_declared].constraint_pending = true;
            if (satisfied)
                bodies.append(n);
            if (satisfied && constrained && !defining_class_postponed)
                r = unordered_constraints(c, n, last_declared_function());
        }
        return r;
    }
    OwnedArray<SyntaxElement> declarators;
    for (auto d : n.elements(first)) {
        if (d.is(PreprocessingOpOrPunc::Semicolon))
            continue;
        for (auto item : d.items(SyntaxKind::MemberDeclaratorList))
            declarators.append(item);
    }
    if (declarators.empty()) {
        /* [class.mem]/3: a member enumeration ([dcl.pre]/5) */
        bool plain = !s.typedef_ && !s.static_ && !s.extern_ && !s.mutable_ &&
                     !s.inline_ && !s.constexpr_ && !s.type.cv();
        if (s.declares_enumeration && plain)
            return AnalysisResult::WellFormed;
        SyntaxElement seq = first_element(n.elements(first - 1));
        if (declares_unnamed_class(seq))
            return anonymous_union_member(c, n, s, access);
        /* [class.nest]/1: a nested class's definition, or its declaration
           ([class.nest]/3) */
        if (plain && seq.size() == 1)
            for (SyntaxElement only : seq.elements())
                if (only.is(SyntaxKind::ClassSpecifier,
                            SyntaxKind::ElaboratedTypeSpecifier))
                    return AnalysisResult::WellFormed;
        /* a nested class, an anonymous union */
        return not_supported_because(
            n, "class.mem",
            "a member declaration without declarators that is no nested class "
            "or anonymous union");
    }
    AnalysisResult result = AnalysisResult::WellFormed;
    for (uint32_t i = 0; i < declarators.size(); i++) {
        SyntaxElement d = declarators[i];
        if (d.is(SyntaxKind::RequiresClause))
            continue;
        /* [class.mem]/1: member-declarator: declarator requires-clause;
           [temp.constr.decl]/3.3: a function declared only, whose
           constraint is checked for the specialization */
        bool satisfied = true;
        if (i + 1 < declarators.size() &&
            declarators[i + 1].is(SyntaxKind::RequiresClause) &&
            declarators[i + 1].size() == 2 && !argument_being_defined(c)) {
            VTRY(cr, member_declarator_constraint(c, n, d, declarators[i + 1],
                                                  satisfied));
        }
        last_declared = {};
        result = worse(result, member_declarator(c, n, d, s, access, false));
        if (last_declared && !satisfied)
            entity_table[last_declared].constraint_unsatisfied = true;
        if (last_declared && satisfied && has_trailing_requires(n, d))
            result = worse(
                result, unordered_constraints(c, n, last_declared_function()));
    }
    return result;
}

/*
 * [dcl.fct]/6 (C++23): the member function just declared in class c, whose
 * first parameter is an explicit object parameter: it shall not be static
 * or virtual or have a cv-qualifier-seq; the forms whose meaning is not
 * analysed (a conversion function, destructor, operator=, a body that
 * uses `this`).  Out of member_declarator, whose frame every nested
 * instantiation pays.
 */
VNOINLINE AnalysisResult SemanticAnalysis::explicit_object_member(
    sema::Class c, SyntaxRef declaration, const DeclaratorMeaning &m,
    bool declared_static, bool declared_virtual)
{
    if (m.conversion_function || m.destructor)
        return not_supported_because(
            declaration, "dcl.fct",
            "an explicit object parameter of a conversion function or "
            "destructor");
    if (m.operator_function && m.implemented == PreprocessingOpOrPunc::Equal)
        /* [class.copy.assign]/1 (CWG2586): whether it declares the class's
           copy or move assignment operator and what that leaves implicit
           is not analysed */
        return not_supported_because(
            declaration, "class.copy.assign",
            "an operator= with an explicit object parameter");
    if (declared_static || declared_virtual || function_qualified())
        return ill_formed_at_token(
            m.id,
            "an explicit object member function shall not be static or "
            "virtual and shall not have a cv-qualifier-seq",
            "dcl.fct");
    if (declaration.is(SyntaxKind::FunctionDefinition)) {
        /* a `this` in the body (a lambda's parameter): no object */
        VTRY(body,
             explicit_object_body(
                 declaration, c,
                 declaration.function_definition().function_body(), false, 0));
    }
    return AnalysisResult::WellFormed;
}

/* [ext:microsoft_declspec] a property has no storage and no entity of its
   own here: the name is held, so a use of it is refused.  Apart, so its
   caller's frame, which class instantiations nest, stays small. */
AnalysisResult SemanticAnalysis::held_property(SyntaxRef declaration,
                                               sema::Class c, TokenIndex id)
{
    const uint32_t name = tokens.identifier(id);
    /* (a name that is a type's too gets no storage here) */
    if (c.scope().bound(name))
        return not_supported_because(
            declaration, "ext.gnu",
            "a property whose name the class already declares");
    const sema::DeclaredDeclaration e = new_held_name(name, c.scope());
    e.bind_in(c.scope());
    entity_table.set(entity_table[e], &EntityDetails::held_because, "ext.gnu");
    note_held(e);
    last_declared = e;
    /* its accessors' names: property ( get = NAME , put = NAME ) */
    MsPropertyAccessors accessors;
    accessors.property = e;
    for (TokenIndex t = declaration.first_token();
         t + 3 < declaration.end_token(); t++) {
        if (tokens[t].kind != TokenKind::Identifier ||
            tokens[t + 2].kind != TokenKind::Identifier ||
            !is_operator(tokens[t + 1], PreprocessingOpOrPunc::Equal))
            continue;
        OwnedBuffer key;
        tokens.spelling(t, key.get());
        if (key.size() == 3 && !memcmp(key.data(), "get", 3))
            accessors.get = tokens.identifier(t + 2);
        if (key.size() == 3 && !memcmp(key.data(), "put", 3))
            accessors.put = tokens.identifier(t + 2);
    }
    ms_properties.append(accessors);
    return AnalysisResult::WellFormed;
}

/*
 *     member-declarator:
 *         declarator virt-specifier-seq_opt pure-specifier_opt
 *         declarator requires-clause
 *         declarator brace-or-equal-initializer_opt
 *         identifier_opt attribute-specifier-seq_opt : constant-expression brace-or-equal-initializer_opt
 *
 * Only the first alternative without its options: a member-declarator
 * node is one with a bit-field, an initializer or a specifier.
 */
AnalysisResult SemanticAnalysis::member_declarator(
    sema::Class c, SyntaxRef declaration, SyntaxElement d, const Specified &s,
    Access access, bool definition, bool initialized)
{
    /* an explicit object parameter makes the member static-like */
    bool is_static = s.static_;
    if (d.is(SyntaxKind::MemberDeclarator)) {
        /* identifier_opt attribute-specifier-seq_opt : constant-expression */
        for (auto x : d.elements())
            if (x.is(PreprocessingOpOrPunc::Colon))
                return member_bit_field(c, declaration, d, s, access);
        /* declarator virt-specifier-seq_opt pure-specifier_opt */
        SyntaxElement inner, initializer;
        bool override_ = false, final_ = false, pure = false;
        uint32_t specifiers = 0, rest = 0;
        for (SyntaxElement part : d.elements()) {
            if (!inner) {
                inner = part;
                continue;
            }
            if (!pure && !rest && virt_specifier(part, override_, final_)) {
                specifiers++;
            } else if (!pure && !rest && part.is(SyntaxKind::PureSpecifier)) {
                pure = true;
                specifiers++;
            } else {
                initializer = part;
                rest++;
            }
        }
        {
            if (specifiers && !rest) {
                virt_override = override_;
                virt_final = final_;
                virt_pure = pure;
                AnalysisResult r = member_declarator(c, declaration, inner, s,
                                                     access, definition);
                virt_override = virt_final = virt_pure = false;
                return r;
            }
            if (specifiers)
                return not_supported_because(
                    d, "class.mem", "a member-declarator with too many parts");
        }
        /* declarator brace-or-equal-initializer: [class.mem]/10 "A
           brace-or-equal-initializer shall appear only in the declaration
           of a data member"; for a non-static one it is a default member
           initializer, analysed where a constructor uses it
           ([class.base.init]/9), a complete-class context ([class.mem]/6) */
        if (rest != 1 || !initializer.is(SyntaxKind::BraceOrEqualInitializer,
                                         SyntaxKind::BracedInitList))
            return not_supported_because(
                d, "class.mem",
                "a member-declarator with an unhandled initializer or suffix");
        last_declared = {};
        /* [class.mem]/8 Example 1: `virtual T f = 0;` with T a function
           type: the `= 0` is a pure-specifier of the function f declares
           (the parser sees no function declarator) */
        if (initializer.is(SyntaxKind::BraceOrEqualInitializer) &&
            initializer.size() == 2) {
            SyntaxElement value;
            for (SyntaxElement part : initializer.elements(1))
                value = part;
            if (value.is_token()) {
                OwnedBuffer spelling;
                tokens.spelling(value.token(), spelling.get());
                if (spelling.size() == 1 && spelling.data()[0] == '0')
                    virt_pure = true;
            }
        }
        size_t dropped = dropped_members.size();
        AnalysisResult declared = member_declarator(c, declaration, inner, s,
                                                    access, definition, true);
        virt_pure = false;
        VTRY(r, declared);
        /* (a member declared twice: no member, and nothing to initialize) */
        if (dropped_members.size() != dropped)
            return r;
        const Optional<sema::Declared> e = last_declared;
        if (e && entity_table[*e].kind == Entity::Kind::Variable &&
            !entity_table[*e].nonstatic_member) {
            /* [temp.inst]/3: the implicit instantiation of a class does not
               instantiate its static data members' definitions; a constexpr
               or inline one's in-class initializer is analysed when the
               member is used (clang), so one that is ill-formed makes
               the specialization no worse (libc++'s
               basic_format_string<wchar_t, ...>::__handles_); the member
               stays undefined */
            const bool lazy =
                instantiation_depth && !explicitly_instantiating &&
                literal_type(entity_table[*e].type) == Constness::Constant &&
                (s.constexpr_ || s.inline_);
            size_t refusals_before = unsupported.size();
            AnalysisResult analysed = AnalysisResult::WellFormed;
            {
                DiagnosticsSuppressedIf hush(diagnostics, lazy);
                analysed = static_member_initializer(d, variable_of(e->index()),
                                                     initializer, s);
            }
            if (lazy && analysed == AnalysisResult::IllFormed) {
                unsupported.resize(refusals_before);
                return AnalysisResult::WellFormed;
            }
            return analysed;
        }
        if (e && entity_table[e].kind == Entity::Kind::Function &&
            entity_table[e].pure)
            return AnalysisResult::WellFormed;
        if (e && (entity_table[e].kind == Entity::Kind::TypedefName ||
                  entity_table[e].kind == Entity::Kind::Function))
            /* [class.mem]/1: only a data member or a pure function takes an
               initializer */
            return ill_formed(d,
                              "an initializer on a member that is no data "
                              "member and no pure virtual function",
                              "class.mem");
        if (!e || entity_table[e].kind != Entity::Kind::Variable)
            /* a pure-specifier ([class.abstract]) */
            return not_supported_because(
                d, "class.abstract",
                "an initializer on a member declaration that declares no "
                "variable");
        if (c.is_union()) {
            /* [class.union]/2: "At most one variant member of a union may
               have a default member initializer" */
            for (sema::Field o : c.members()) {
                if (o != e && variant_initialized(field_of(o)))
                    return ill_formed(declaration,
                                      "initializing multiple members of "
                                      "union",
                                      "class.union");
            }
        }
        /* [ext:clang_later_edition_features] before C++11 */
        if (!tokens.files.behavior.has(
                LanguageFeature::DefaultMemberInitializers) &&
            !instantiation_depth) {
            VTRY(extension, extension_used(DiagnosticId::SemaCxx11Extension,
                                           SyntaxRef(initializer).first_token(),
                                           "default member initializers"));
        }
        entity_table.set(entity_table[e], &EntityDetails::default_initializer,
                         SyntaxRef(initializer));
        return AnalysisResult::WellFormed;
    }
    if (!s.has_type && declares_special_member(c, d))
        /* a cv-qualifier or another specifier with a constructor */
        return ill_formed(declaration,
                          "a constructor declared with a specifier "
                          "or cv-qualifier but no type",
                          "class.ctor");
    if (s.cxx_thread_local && !is_static)
        /* [dcl.stc]/3: "It shall be applied only to the declaration of a
           variable of namespace or block scope, to a structured binding
           declaration, or to the declaration of a static data member." */
        return ill_formed(declaration,
                          "thread_local is only allowed on variable "
                          "declarations and static data members",
                          "dcl.stc");
    QualifiedType type = s.type;
    /* (a property declared x[] takes its indices as the accessors'
       arguments: no array type) */
    if (s.gnu_flags.has(GnuFlag::MsProperty))
        for (TokenIndex t = d.first_token(); t < d.end_token(); t++)
            if (tokens[t].kind == TokenKind::OperatorOrPunctuator &&
                preprocessing_op_or_punc_primary(tokens[t].op_or_punc) ==
                    PreprocessingOpOrPunc::LeftBracket)
                return not_supported_because(declaration, "ext.gnu",
                                             "a __declspec property array");
    DeclaratorMeaning m;
    m.ext_vector.allowed = s.ext_vector.allowed;
    m.alignas_allowed = true;
    function_cv = cv_none;
    function_ref = RefQualifier::None;
    /* a typedef's cv-qualifier-seq is its function type's ([dcl.fct]/6) */
    in_member_declarator = !s.typedef_;
    function_parameters.clear();
    AnalysisResult r = AnalysisResult::WellFormed;
    size_t pending = pending_enable_ifs.size();
    {
        /* (clang's error for a run-time bound of a member: "fields must
           have a constant size") */
        ScopedValue<bool> constant_bound(constant_bound_declarator, true);
        /* [ext:gnu_attributes] a member function's enable_if conditions on
           its parameters are evaluated per call (enable_if_declared) */
        ScopedValue<bool> deferral(enable_if_deferral_allowed, true);
        pending = pending_enable_ifs.size();
        r = declarator(declaration, d, type, m);
    }
    in_member_declarator = false;
    /* [dcl.fct]/6: a typedef-name's top-level function type may be
       qualified, and a non-static member function's: one declared through
       a typedef-name of a qualified function type has its
       cv-qualifier-seq and ref-qualifier ([class.mfct.non-static]/5) */
    if (r == AnalysisResult::WellFormed && !s.typedef_ && !s.static_ &&
        function_cv == cv_none && function_ref == RefQualifier::None) {
        const struct Type &f = type_table[type.unqualified()];
        if (f.kind == Type::Kind::Function &&
            (f.function_cv || f.function_ref != RefQualifier::None)) {
            function_cv = f.function_cv;
            function_ref = f.function_ref;
            type = QualifiedType::make(
                type_table.function_qualified(type.unqualified(), cv_none,
                                              RefQualifier::None),
                type.cv());
        }
    }
    if (r == AnalysisResult::WellFormed && !s.typedef_)
        r = misplaced_function_qualifiers(declaration, type, false);
    if (r != AnalysisResult::WellFormed)
        return r;
    /* [dcl.fct]/6 (C++23): "a member function with an explicit object
       parameter" is not static ([class.static.mfct] "static member
       function" excludes it) but has no `this`: kept as a member whose
       object is its first argument */
    bool explicit_object =
        function_explicit_object &&
        type_table[type.unqualified()].kind == Type::Kind::Function;
    function_explicit_object = false;
    if (explicit_object) {
        VTRY(checked,
             explicit_object_member(c, declaration, m, is_static, s.virtual_));
        is_static = true;
    }
    /* C++11 [dcl.constexpr]/8: "A constexpr specifier for a non-static
       member function that is not a constructor declares that member
       function to be const" (C++14 dropped it) */
    if (s.constexpr_ && !is_static &&
        tokens.files.behavior.edition < StandardEdition::Cplusplus14 &&
        type_table[type.unqualified()].kind == Type::Kind::Function)
        function_cv |= cv_const;
    /* [dcl.fct.default]: a member function's default arguments are a
       complete-class context ([class.mem]/6): analysed with the class
       complete (member_default_arguments) */
    bool has_defaults = false;
    for (const ParameterMeaning &p : function_parameters)
        if (p.default_argument)
            has_defaults = true;
    OwnedArray<ParameterMeaning> parameters;
    for (const ParameterMeaning &p : function_parameters)
        parameters.append(p);
    if (!m.has_id || !m.qualifier.is_global())
        return not_supported_because(
            declaration, "class.mem",
            "a member declarator with no name or a qualified name");
    /* [ext:gnu_attributes] the declaration's and the declarator's */
    join_gnu_attributes(m, s);
    /* clang's layout of a data member keeps alignments up to 2^28 only */
    if (m.aligned > (static_cast<uint64_t>(1) << 28))
        return not_supported_because(declaration, "dcl.align",
                                     "a member alignment above 2^28");
    if (m.gnu_flags.has(GnuFlag::MsProperty) && m.has_id &&
        m.qualifier.is_global() && !s.typedef_ && !s.static_ && !s.extern_ &&
        !s.inline_)
        return held_property(declaration, c, m.id);
    /* [ext:gnu_asm_labels] a member's: not yet */
    if (m.asm_label)
        return not_supported_because(declaration, "ext.gnu",
                                     "an asm label on a member");
    /* [class.mem]/1 (n4861 [dcl.type]/2): only a constructor, destructor
       or conversion function omits the decl-specifier-seq's type: a member
       named by a plain identifier that is no constructor (static member();)
       has none (clang: "a type specifier is required") */
    if (!s.has_type && DeclaratorParts(d).unqualified() &&
        DeclaratorParts(d).unqualified().is_identifier())
        return ill_formed(declaration,
                          "a decl-specifier-seq, omitted only by a "
                          "constructor, destructor or conversion function",
                          "class.mem");
    if (!s.has_type)
        return not_supported_because(
            declaration, "dcl.type",
            "a member declaration without a type specifier");
    if (s.typedef_) {
        if (s.static_ || s.inline_ || s.constexpr_ || s.virtual_ ||
            m.gnu_flags.without(GnuFlag::DefaultVisibility |
                                GnuFlag::Nodebug) ||
            m.section)
            return not_supported_because(declaration, "dcl.typedef",
                                         "a member typedef with a specifier "
                                         "or attribute");
        if (m.ext_vector.given()) {
            VTRY(vr, clang_ext_vector_type(declaration, m, type));
        }
        VTRY_VALUE(t,
                   typedef_declarator(declaration, m.id, type, s, m.aligned));
        AnalysisResult made = member_typedef(c, declaration, t, access);
        if (type_table[type.unqualified()].kind == Type::Kind::Function &&
            type_table[s.type.unqualified()].kind != Type::Kind::Function) {
            EntityIndex e = entity_table.find(c, tokens.identifier(t.name));
            if (e && entity_table[e].kind == Entity::Kind::TypedefName)
                function_declarator_typedefs.append(e);
        }
        return made;
    }
    if (m.ext_vector.given())
        return not_supported_because(
            declaration, "ext.clang",
            "ext_vector_type on a declaration that is no typedef");
    /* [dcl.stc]/8: "The mutable specifier shall appear only in the
       declaration of a non-static data member whose type is neither
       const-qualified nor a reference type." */
    /* [impl.clang] -fms-compatibility: a mutable reference is
       allowed there (a warning) */
    Type::Kind mutable_kind = type_table[type.unqualified()].kind;
    bool mutable_reference = mutable_kind == Type::Kind::LvalueReference ||
                             mutable_kind == Type::Kind::RvalueReference;
    if (mutable_reference && tokens.files.behavior.microsoft_compatibility)
        mutable_reference = false;
    if (s.mutable_ && (mutable_kind == Type::Kind::Function ||
                       type.cv().has(cv_const) || mutable_reference))
        return ill_formed_at_token(m.id,
                                   "the mutable specifier shall appear only "
                                   "in the declaration of a non-static data "
                                   "member whose type is neither "
                                   "const-qualified nor a reference type",
                                   "dcl.stc");
    /* [dcl.constexpr]/1: "The constexpr specifier shall be applied only to
       the definition of a variable or variable template or the declaration
       of a function or function template" (clang: "non-static data member
       cannot be constexpr") */
    if (s.constexpr_ && !is_static &&
        type_table[type.unqualified()].kind != Type::Kind::Function)
        return ill_formed_at_token(m.id,
                                   "a non-static data member shall not be "
                                   "constexpr",
                                   "dcl.constexpr");
    /* [class.mem]/11: "A member shall not be declared with the extern
       storage-class-specifier." */
    if (s.extern_)
        return ill_formed_at_token(m.id,
                                   "a member shall not be declared with the "
                                   "extern storage-class-specifier",
                                   "class.mem");
    uint32_t name = tokens.identifier(m.id);
    bool is_function =
        type_table[type.unqualified()].kind == Type::Kind::Function;
    /* [dcl.constinit]/1: "applied only to a declaration of a variable with
       static or thread storage duration": of members, a static data
       member */
    if (s.constinit_ && (is_function || !s.static_))
        return ill_formed_at_token(m.id,
                                   "the constinit specifier shall be applied "
                                   "only to a declaration of a variable with "
                                   "static or thread storage duration",
                                   "dcl.constinit");
    /* (a function type a member typedef of the class gives, written with a
       function declarator (typedef Token &state_type(Token &);), is no
       function type a dependent type gave) */
    bool typedef_with_declarator = false;
    for (TokenIndex t = declaration.first_token();
         is_function && !s.typedef_ && t < m.id; t++) {
        if (tokens[t].kind != TokenKind::Identifier)
            continue;
        EntityIndex named = entity_table.find(c, tokens.identifier(t));
        if (!named)
            continue;
        for (EntityIndex f : function_declarator_typedefs)
            if (entity_table[f].name == entity_table[named].name &&
                entity_table[f].enclosing == entity_table[named].enclosing)
                typedef_with_declarator = true;
    }
    if (is_function && !s.typedef_ && !typedef_with_declarator &&
        type_table[s.type.unqualified()].kind == Type::Kind::Function &&
        type == s.type && c.instantiated())
        /* [temp.spec]/8: "If a function declaration acquired its function type
           through a dependent type without using the syntactic form of a
           function declarator, the program is ill-formed" */
        return ill_formed_at_token(m.id,
                                   "a function declaration shall not acquire "
                                   "its function type through a dependent type "
                                   "without a function declarator",
                                   "temp.spec");
    bool placeholder_return = is_function && contains_placeholder(type);
    if (placeholder_return) {
        /* [dcl.spec.auto]/10: "A virtual function shall not have a
           declared return type that uses a placeholder type." */
        /* ([impl.clang] the function is kept, for error recovery: a class
           that overrides it is dynamic all the same) */
        if (s.virtual_ || virt_override || virt_final || virt_pure)
            (void)recovered_error_at(m.id,
                                     "a virtual function shall not have a "
                                     "declared return type that uses a "
                                     "placeholder type",
                                     "dcl.spec.auto");
        if (!tokens.files.behavior.has(LanguageFeature::ReturnTypeDeduction) ||
            m.destructor || m.literal_operator ||
            (m.operator_function && m.allocation != AllocationFunction::None))
            return not_supported_because(
                declaration, "dcl.spec.auto",
                "a placeholder return type of a member of a kind not handled");
    }
    if (!is_function && contains_placeholder(type)) {
        /* [dcl.spec.auto]/6: the subclause lists where a placeholder type may
           appear: a non-static data member is none of them
           ("'auto' not allowed in non-static struct member") */
        if (!is_static) {
            AnalysisResult checked =
                access_error(m.id,
                             "a placeholder type is not allowed in a "
                             "non-static data member",
                             "dcl.spec.auto");
            if (checked != AnalysisResult::WellFormed)
                return checked;
            /* ([impl.clang] the member stays, of type int) */
            type = QualifiedType::make(
                type_table.fundamental(FundamentalType::Int), cv_none);
        }
        /* [dcl.spec.auto]/4 with [dcl.type.auto.deduct]: the type is
           deduced from the initializer, and a declaration without one has
           nothing to deduce it from (clang: "declaration of variable 'a'
           with deduced type 'const auto' requires an initializer") */
        if (is_static && !initialized)
            return ill_formed_at_token(m.id,
                                       "a static data member whose type has "
                                       "a placeholder needs an initializer",
                                       "dcl.spec.auto");
    }
    /* [dcl.fct.spec]/2: "The virtual specifier shall be used only in the
       initial declaration of a non-static class member function" */
    if (s.virtual_ && !is_function)
        return ill_formed_at_token(m.id,
                                   "the virtual specifier shall be used only "
                                   "in the declaration of a non-static "
                                   "member function",
                                   "dcl.fct.spec");
    if ((is_function && (m.aligned || m.gnu_flags.has(GnuFlag::Packed))) ||
        (!is_function && m.gnu_flags.has(GnuFlag::Used)))
        return not_supported_because(
            declaration, "ext.gnu",
            "a member function with aligned or packed, or a member with used");
    /* a member's symbol attributes (a member function's weak and section,
       a static data member's, a data member's function attributes) are not
       analysed yet; on a non-static data member they are GCC's error */
    GnuFlags static_member_symbol_flags =
        gnu_visibility_flags | GnuFlag::AbiTag | GnuFlag::Selectany |
        GnuFlag::ExcludeFromExplicitInstantiation;
    /* (a static data member's require_constant_initialization asks for a
       diagnostic of its definition's initializer, which changes nothing
       generated) */
    GnuFlags unhandled = GnuFlag::Weak | GnuFlag::Mode | GnuFlag::Constructor |
                         GnuFlag::Destructor | GnuFlag::Cleanup;
    if (is_function || !is_static)
        unhandled |= GnuFlag::RequireConstantInitialization;
    /* (a member function's section is its definition's: abseil's
       LowLevelAlloc::Alloc) */
    if (!is_function)
        unhandled |= GnuFlag::Section;
    /* (nodebug on a data member: clang ignores it on a non-static one and
       a static one has no line rows; it changes no code either way) */
    GnuFlags function_flags = (gnu_inline_flags | gnu_function_symbol_flags)
                                  .without(GnuFlag::Nodebug);
    /* ([impl.clang] visibility on a non-static data member is ignored,
       without a warning: it has no symbol) */
    /* [ext:gnu_attributes] clang: "declaration of 'X' must be in a global
       context" */
    if (m.gnu_flags.has(GnuFlag::WeakRef))
        return ill_formed(declaration,
                          "a weakref declaration shall be in a global context",
                          "ext.gnu");
    unhandled |= GnuFlag::Alias | GnuFlag::InternalLinkage;
    if (m.gnu_flags.any(unhandled) ||
        (!is_function && !is_static &&
         m.gnu_flags.any(function_flags.without(gnu_visibility_flags))) ||
        (!is_function && is_static &&
         m.gnu_flags.any(function_flags.without(static_member_symbol_flags))))
        return not_supported_because(declaration, "ext.gnu",
                                     "a member with a GNU symbol or function "
                                     "attribute that is not handled");
    /* [class.mem]/20: "If T is the name of a class, then each of the
       following shall have a name different from T: every static data
       member of class T; every member function of class T ...; every
       member of class T that is itself a type ..." (and [class.mem]/21 a
       non-static data member, when the class has a constructor) */
    if (name == c.name() && (is_function || is_static))
        return ill_formed_at_token(m.id,
                                   "a member function or static data member "
                                   "of a class shall have a name different "
                                   "from the class",
                                   "class.mem");
    Optional<sema::Declared> prior = c.scope().bound(name);
    /* [basic.scope.hiding]/2: "If a class name or enumeration name and a
       variable, data member, function, or enumerator are declared in the same
       declarative region (in any order) with the same name ..., the class or
       enumeration name is hidden wherever the variable, data member, function,
       or enumerator name is visible." */
    Optional<sema::Declared> hides;
    /* (one a using-declaration brought into the class is declared in it
       too, [namespace.udecl]/1) */
    if (prior &&
        (entity_table[*prior].enclosing == c ||
         entity_table.bound_by_using(c, name)) &&
        (entity_table[*prior].kind == Entity::Kind::ClassType ||
         entity_table[*prior].kind == Entity::Kind::Enumeration)) {
        hides = prior;
        prior = {};
    }
    /* [namespace.udecl]/15 (C++20 /14): the functions of a base class a
       using-declaration brought into the class, which a member function of
       the name declared here joins as an overload, or hides one of them
       (overload_set) */
    Optional<sema::Declared> introduced;
    /* /14: ... or its member function templates, which are candidates
       beside the function */
    Optional<sema::Declared> introduced_templates;
    if (prior && entity_table[*prior].enclosing != c) {
        if (is_function && entity_table[*prior].kind == Entity::Kind::None &&
            member_function_template_of(prior) &&
            entity_table.bound_by_using(c, name) && !m.conversion_function &&
            !m.destructor) {
            introduced_templates = prior;
            prior = {};
        } else if (is_function &&
                   entity_table[*prior].kind == Entity::Kind::Function &&
                   entity_table[*prior].special ==
                       Entity::SpecialMember::None &&
                   entity_table.bound_by_using(c, name) &&
                   !m.conversion_function && !m.destructor) {
            introduced = prior;
            prior = {};
        } else {
            /* a name a using-declaration or a member enumeration's
               enumerator brought into the class */
            return not_supported_because(
                declaration, "class.mem",
                "a member with the name of one introduced by using or an "
                "enumerator");
        }
    }
    Optional<sema::Declared> overloads;
    /* [temp.mem]/2: member function templates of the name declared before
       are overloaded with this function: it heads the name's chain, and
       keeps their held name */
    Optional<sema::Declared> templates;
    if (prior && is_function &&
        entity_table[*prior].kind == Entity::Kind::None &&
        entity_table[*prior].enclosing == c &&
        member_function_template_of(prior) && !m.destructor) {
        templates = prior;
        prior = {};
    }
    if (prior && is_function &&
        entity_table[*prior].kind == Entity::Kind::Function &&
        entity_table[*prior].special == Entity::SpecialMember::None) {
        /* [over.load]/2: "Certain function declarations cannot be
           overloaded: Function declarations that differ only in the return
           type ... Member function declarations with the same name, the
           same parameter-type-list, and the same trailing
           requires-clause cannot be overloaded if any of them is a static
           member function declaration."  The cv-qualifier-seq of a member
           function is part of its type ([dcl.fct]/1), so one that differs
           in it is another function */
        for (sema::Declared o : overloads_of(prior)) {
            const Entity &x = entity_table[o];
            /* the base's functions after the class's own are no conflict */
            if (x.enclosing != c)
                break;
            if (!same_parameters(type_table, x.type.unqualified(),
                                 type.unqualified()))
                continue;
            /* [ext:gnu_attributes] [impl.clang] a function with clang's
               enable_if is another than one without */
            /* (two with conditions are overloads: the conditions, a
               member's analysed per call, are not compared) */
            if (x.gnu_flags.has(GnuFlag::EnableIf) ||
                m.gnu_flags.has(GnuFlag::EnableIf))
                continue;
            /* conversion functions to different types have different
               names ([class.conv.fct]/1), here one */
            if (m.conversion_function && x.type != type)
                continue;
            /* [basic.scope.declarative]/4, [over.load]/2: member functions
               with trailing requires-clauses can overload on constraints */
            if (x.constraint_unsatisfied || x.trailing_requires ||
                has_trailing_requires(declaration, d))
                continue;
            if ((placeholder_return || x.placeholder_return) &&
                x.has_qualifiers(function_cv, function_ref) &&
                x.nonstatic_member == !is_static)
                return not_supported_because(
                    declaration, "dcl.spec.auto",
                    "a redeclaration beside a member function with a "
                    "placeholder return type");
            if (x.kind == Entity::Kind::Function &&
                x.explicit_object != explicit_object &&
                (explicit_object || x.nonstatic_member))
                /* [over.load]/2: the parameter-type-lists compared with
                   the implied object parameter's: not analysed */
                return not_supported_because(
                    declaration, "over.load",
                    "an explicit object member function beside an implicit "
                    "object one of its name");
            /* [over.load]/2.3: "Member function declarations with the same
               name, the same parameter-type-list, and the same trailing
               requires-clause cannot be overloaded if any, but not all,
               have a ref-qualifier" */
            if (x.nonstatic_member && !is_static &&
                (x.member_ref == RefQualifier::None) !=
                    (function_ref == RefQualifier::None))
                return ill_formed_at_token(m.id,
                                           "member function declarations "
                                           "with the same name and the same "
                                           "parameter-type-list cannot be "
                                           "overloaded if any, but not all, "
                                           "have a ref-qualifier",
                                           "over.load");
            if (x.has_qualifiers(function_cv, function_ref) &&
                x.nonstatic_member == !is_static && x.type == type)
                /* [class.mem]/5 */
                return member_declared_twice(declaration, m.id);
            if (x.has_qualifiers(function_cv, function_ref) &&
                x.nonstatic_member == !is_static)
                return ill_formed_at_token(m.id,
                                           "function declarations that differ "
                                           "only in the return type cannot be "
                                           "overloaded",
                                           "over.load");
            if (x.nonstatic_member != !is_static)
                return ill_formed_at_token(m.id,
                                           "member function declarations "
                                           "with the same name and the same "
                                           "parameter-type-list cannot be "
                                           "overloaded if any of them is a "
                                           "static member function "
                                           "declaration",
                                           "over.load");
        }
        overloads = prior;
        prior = {};
    }
    if (prior) {
        if (entity_table[*prior].kind == Entity::Kind::None)
            return not_supported_because(declaration, "over",
                                         "a member overloading a name whose "
                                         "declaration was not analysed");
        OwnedBuffer spelling;
        tokens.spelling(m.id, spelling.get());
        if (spelling.size() == 1 && spelling.data()[0] == '_')
            /* C++26's name-independent declarations (P2169): _ may be
               declared again */
            return not_supported_because(declaration, "basic.scope.scope",
                                         "a repeated member named _");
        /* [class.mem]/5: "A member shall not be declared twice in the
           member-specification" */
        return member_declared_twice(declaration, m.id);
    }
    Optional<sema::Declared> e;
    if (is_function) {
        /* [class.static.mfct]/2: "A static member function shall not be
           virtual ... A static member function shall not be declared
           const, volatile, or const volatile." */
        if (is_static && function_qualified())
            return ill_formed_at_token(m.id,
                                       "a static member function shall not "
                                       "be declared const, volatile, or "
                                       "const volatile",
                                       "class.static.mfct");
        const sema::FunctionDeclaration function = new_function(name, c);
        e = function;
        function.declare_type(type);
        function.declare_exceptions(
            resolved_exceptions(m.exceptions, type, m.gnu_flags));
        if (deferred_noexcept) {
            PendingNoexcept p;
            p.function = function;
            p.specifier = deferred_noexcept;
            p.first_parameter = deferred_first_parameter;
            p.parameter_count = deferred_parameter_count;
            p.cv = function_cv;
            pending_noexcepts.append(p);
            deferred_noexcept = SyntaxRef();
        }
        entity_table[function].placeholder_return = placeholder_return;
        SyntaxRef requires_clause = trailing_requires_clause(declaration, d);
        entity_table[function].trailing_requires =
            static_cast<bool>(requires_clause);
        if (requires_clause)
            entity_table.set(entity_table[function],
                             &EntityDetails::trailing_constraint,
                             requires_clause);
        entity_table[function].explicit_object = explicit_object;
        if (!is_static)
            function.declare_nonstatic_member(function_cv, function_ref);
        /* [class.mfct]/1: "A member function may be defined in its class
           definition, in which case it is an inline member function
           ([dcl.inline])" */
        /* clang, in every edition: "constexpr member function not allowed in
           struct with virtual base class" */
        if (s.constexpr_ && !is_static && c.has_virtual_bases())
            return ill_formed(declaration,
                              "a constexpr member function is not allowed in "
                              "a class with virtual base classes",
                              "dcl.constexpr");
        if (definition || s.inline_ || s.constexpr_)
            function.declare_inline();
        /* [dcl.constexpr]/1: constexpr makes it inline; its body's rules
           and its invocations in constant expressions are the evaluator's
           (S6) */
        entity_table[function].constexpr_ = s.constexpr_;
        /* [dcl.constexpr]/2: "A function or constructor declared with the
           consteval specifier is called an immediate function."  A call of
           a member one, an operator's too, is an immediate invocation
           ([expr.const]/13) */
        entity_table[function].immediate = s.consteval_;
        /* [support.srcloc.cons]: std::source_location::current()'s value
           is the call site's, a default argument's use too, and its class
           value is not kept as constant data: it stays a call made at run
           time, which passes the site's __builtin_source_location() */
        if (function.name() && named(*e, "current") &&
            named(c, "source_location")) {
            sema::Scope around = c.enclosing();
            while (!around.is_global() && entity_table[around].inline_)
                around = around.parent();
            if (around.std_namespace())
                entity_table[function].immediate = false;
        }
        if (definition)
            function.define();
        /* [ext:gnu_attributes] its symbol's; and unavailable, which a
           use answers */
        set_gnu_attributes(function, m,
                           gnu_function_symbol_flags | gnu_inline_flags |
                               GnuFlag::EnableIf | GnuFlag::Used |
                               GnuFlag::Unavailable | GnuFlag::Section);
        diagnose_if_declared(declaration, function);
        if (pending_enable_ifs.size() != pending)
            enable_if_declared(declaration, function);
        if (m.operator_function) {
            function.declare_operator(m.implemented);
            entity_table.set(entity_table[function], &EntityDetails::allocation,
                             m.allocation);
            VTRY(checked, operator_function_declaration(declaration, function));
        }
        if (m.conversion_function) {
            /* [class.conv.fct]/1: "A conversion function shall have no
               non-object parameters" */
            const struct Type &f = type_table[type.unqualified()];
            if (f.parameter_count || f.variadic)
                return ill_formed_at_token(m.id,
                                           "a conversion function shall have "
                                           "no non-object parameters",
                                           "class.conv.fct");
            entity_table[function].conversion_function = true;
            function.declare_explicit(s.explicit_);
        }
        if (m.literal_operator) {
            VTRY(checked, literal_operator_declaration(declaration, function));
        }
        if (has_defaults) {
            /* [basic.stc.dynamic.allocation]/1: "The first parameter
               shall not have an associated default argument"; a later one
               may (LLVM's yaml::Node::operator new(size_t,
               BumpPtrAllocator &, size_t Alignment = 16)) */
            if (entity_table[function].details().allocation !=
                    AllocationFunction::None &&
                !parameters.empty() && parameters[0].default_argument)
                return ill_formed(declaration,
                                  "the first parameter of an allocation "
                                  "function shall not have a default "
                                  "argument",
                                  "basic.stc.dynamic.allocation");
            if (entity_table[function].operator_function &&
                entity_table[function].details().allocation ==
                    AllocationFunction::None &&
                entity_table[function].details().implemented !=
                    PreprocessingOpOrPunc::LeftParenthesis)
                /* [over.oper]/10 */
                return ill_formed(declaration,
                                  "an operator function cannot have default "
                                  "arguments",
                                  "over.oper");
            defer_default_arguments(function, declaration, parameters);
        }
        VTRY(v, virtual_member(c, function, declaration, m.id, s.virtual_));
    } else if (has_defaults) {
        /* /3: a default argument of a member that is not a function */
        return ill_formed(declaration,
                          "default arguments can only be specified for "
                          "parameters in a function declaration",
                          "dcl.fct.default");
    } else if (is_static) {
        /* [class.static.data]/3: "The declaration of a non-inline static
           data member in its class definition is not a definition and may
           be of an incomplete type other than cv void." */
        /* [dcl.constexpr]/10: "A constexpr specifier used in an object
           declaration declares the object as const"; [dcl.constexpr]/1 a
           constexpr static data member is an inline variable, defined by
           its declaration in the class (its initializer:
           static_member_initializer) */
        if (s.constexpr_)
            type = add_cv(type, cv_const);
        if (is_local_class(c))
            /* [class.local]/4: "A local class cannot have static data
               members" (a class nested in one neither) */
            return ill_formed(declaration,
                              "a local class cannot have static data members",
                              "class.local");
        if (abstract_class(type))
            return not_supported_because(
                declaration, "class.static.data",
                "a static data member of abstract class type");
        const sema::VariableDeclaration variable = new_variable(name, c);
        e = variable;
        variable.declare_type(type);
        /* [class.static.data]/1: "A static data member is not part of the
           subobjects of a class." */
        if (s.inline_)
            variable.declare_inline();
        /* (before C++17 the specification of a pointer or reference to
           function is not part of its type) */
        if (m.exceptions.written)
            entity_table[variable].exceptions = m.exceptions;
        if (s.inline_)
            variable.define();
        entity_table[variable].initializer_declared = initialized;
        /* [basic.stc.thread]: one object per thread; [dcl.constinit]/1:
           the definition outside the class is checked too */
        entity_table[variable].c11_thread_local = s.c11_thread_local;
        entity_table[variable].cxx_thread_local = s.cxx_thread_local;
        entity_table[variable].constinit_ = s.constinit_;
        set_gnu_attributes(variable, m, static_member_symbol_flags);
        /* its first declaration, which a name found refers to (the
           definition outside the class is a later one) */
        declare_name(declaration, variable, m.id, type, declarations_claimable);
        /* [class.static.data]/3, [dcl.init]/12: an inline one without an
           initializer is defined here, default-initialized */
        if (s.inline_ && !initialized) {
            bool constructed = false;
            VTRY(made, default_initialize_variable(declaration, variable, type,
                                                   s.constexpr_, constructed));
        }
    } else {
        if (s.inline_)
            /* [dcl.inline]/5: "The inline specifier shall not appear on a
               block scope declaration or on the declaration of a function
               parameter."  On a non-static data member it is clang's
               error, from [dcl.inline]/1's "applied only to the
               declaration of a variable or function" */
            return ill_formed_at_token(m.id,
                                       "the inline specifier can be applied "
                                       "only to the declaration or definition "
                                       "of a variable or function",
                                       "dcl.inline");
        /* a copy: size_of_type and define_class_instantiation can grow type_table */
        const struct Type record = type_table[type.unqualified()];
        if (c.is_union() &&
            (record.kind == Type::Kind::LvalueReference ||
             record.kind == Type::Kind::RvalueReference) &&
            !tokens.files.behavior.microsoft_extensions)
            /* [class.union]/4: "If a union contains a non-static data
               member of reference type the program is ill-formed." (a
               Microsoft extension allows it) */
            return ill_formed_at_token(m.id,
                                       "a union shall not have a non-static "
                                       "data member of reference type",
                                       "class.union");
        /* [temp.inst]/2: a member class only declared so far (in-class
           deferred, or an out-of-class member class definition of a class
           template specialization) */
        if (record.kind == Type::Kind::ClassType) {
            if (!define_deferred_member_class(class_of(type), true))
                complete_member_class(class_of(type));
        }
        uint64_t size = size_of_type(type);
        if (record.kind == Type::Kind::ClassType && !size &&
            entity_table[record.entity].kind == Entity::Kind::ClassType &&
            entity_table[record.entity].instantiation &&
            !entity_table[record.entity].defined &&
            !instantiations[entity_table[record.entity].instantiation]
                 .defining) {
            /* [temp.inst]/2: a member of class template specialization type
               needs a completely-defined type, so the specialization is
               defined here, though its argument is the class being defined
               (an incomplete argument is fine: D<E> in E, with D's member
               function bodies instantiated only when used, /4) */
            Optional<sema::Declared> done;
            AnalysisResult r2 = define_class_outside(
                SyntaxRef(), entity_table[record.entity].instantiation.index(),
                done);
            if (r2 != AnalysisResult::WellFormed)
                return r2;
            size = size_of_type(type);
        }
        bool is_reference = record.kind == Type::Kind::LvalueReference ||
                            record.kind == Type::Kind::RvalueReference;
        if (is_reference)
            /* [expr.sizeof]/2 gives sizeof(T&) as sizeof(T), but the member
               is laid out as a pointer ([abi:class-types]); the referenced
               type may be incomplete ([dcl.ref]/1: "a reference to
               incomplete type") */
            size = pointer_size();
        bool is_void = record.kind == Type::Kind::Fundamental &&
                       record.fundamental == FundamentalType::Void;
        if (record.kind == Type::Kind::ClassType &&
            entity_table[record.entity].kind != Entity::Kind::ClassType) {
            uint32_t inst = entity_table[record.entity].instantiation.number();
            /* [temp.inst]/1: a member of a specialization whose implicit
               instantiation is ill-formed: a follow-on of the error
               reported there (clang drops the specialization's bad
               members and keeps the class, which is not modelled) */
            if (inst && instantiations[InstantiationRef::from_number(inst)]
                            .class_ill_formed) {
                auto refused = not_supported_because(
                    declaration, "temp.inst",
                    "a data member of a class specialization whose "
                    "instantiation is ill-formed");
                unsupported[unsupported.size() - 1].follows_error = true;
                return refused;
            }
            if (inst && instantiations[InstantiationRef::from_number(inst)]
                            .has_failure) {
                unsupported.append(
                    instantiations[InstantiationRef::from_number(inst)]
                        .failure);
                return AnalysisResult::Unsupported;
            }
            return not_supported_because(
                declaration, "class.mem",
                "a data member whose class type is not known as a class");
        }
        bool no_bytes = record.kind == Type::Kind::ClassType &&
                        entity_table[record.entity].no_bytes;
        if (record.kind == Type::Kind::ClassType && !size && !no_bytes) {
            /* [class.mem]/15: "The type of a non-static data member shall
               not be an incomplete type"; clang drops the member and
               goes on with the class complete */
            entity_table[c].member_ill_formed = true;
            return recovered_error_at(m.id,
                                      "the type of a non-static data member "
                                      "shall not be an incomplete type",
                                      "class.mem");
        }
        /* [basic.def]/5 (a member's declaration defines it,
           [basic.def]/2) */
        if (abstract_class(type))
            return ill_formed_at_token(m.id,
                                       "the type of a non-static data member "
                                       "shall not be an abstract class type",
                                       "basic.def");
        if (is_void) {
            /* [class.mem]/15: "The type of a non-static data member shall
               not be an incomplete type"; clang drops the member and
               goes on with the class (an explicit instantiation's error
               is its own) */
            const char *rule = "the type of a non-static data member shall "
                               "not be an incomplete type";
            if (explicitly_instantiating)
                return ill_formed_at_token(m.id, rule, "class.mem");
            return recovered_error_at(m.id, rule, "class.mem");
        }
        /* (an array of unknown bound, clang's and GCC's flexible array
           member, and an array of zero elements, their extension
           (declarator_meaning warns of it), take no bytes: glibc's struct
           file_handle) */
        if (!size && !no_bytes && record.kind != Type::Kind::Array)
            return not_supported_because(
                declaration, "class.mem",
                "a data member of a type with no size");
        auto alignment = static_cast<uint32_t>(alignment_of_type(type));
        if (is_reference)
            alignment = static_cast<uint32_t>(pointer_size());
        if (!alignment)
            return not_supported_because(
                declaration, "class.mem",
                "a data member of a type with unknown alignment");
        /* its offset is the layout's, at the closing }
           ([abi:class-types]), with [ext:gnu_attributes]' aligned and
           packed */
        /* [ext:gnu_attributes] a member of a typedef-name's type declared
           with aligned */
        uint32_t named = typedef_alignment_of(s, type);
        VTRY(checked, array_element_alignment(declaration, type, named));
        e = make_data_member(c, name, type);
        entity_table[*e].mutable_member = s.mutable_;
        entity_table.set(entity_table[*e], &EntityDetails::alignment,
                         static_cast<uint32_t>(m.aligned));
        if (named > entity_table[*e].details().alignment)
            entity_table.set(entity_table[*e], &EntityDetails::alignment,
                             named);
        /* (layout takes one flag, and clang unpacks a member of non-POD
           class packed by its class only: both written is not told apart) */
        if (m.gnu_flags.has(GnuFlag::Packed) &&
            entity_table[c].gnu_flags.has(GnuFlag::Packed) &&
            type_table[type.unqualified()].kind == Type::Kind::ClassType)
            return not_supported_because(
                declaration, "ext.gnu",
                "a packed member of class type in a packed class");
        entity_table[*e].gnu_flags =
            (m.gnu_flags | entity_table[c].gnu_flags) & GnuFlag::Packed;
        /* [dcl.attr.nouniqueaddr]/2: the declaration's or the
           declarator's */
        /* (clang's Microsoft ABI ignores [[no_unique_address]]: the member
           is an ordinary one there) */
        entity_table[*e].no_unique_address =
            !tokens.files.behavior.microsoft_abi &&
            (s.gnu_flags | m.gnu_flags).has(GnuFlag::NoUniqueAddress);
    }
    entity_table[*e].linkage_of_name = c.linkage_of_name();
    entity_table[*e].access = access;
    entity_table.add_declaration(*e, declaration);
    entity_table.set(entity_table[*e], &EntityDetails::hidden_type,
                     index_of(hides));
    if (overloads) {
        /* another member function of the set, last in its chain */
        sema::Function last =
            last_overload(function_or_none(index_of(overloads)), scope_at(c));
        /* before the base's functions, if any */
        entity_table.set(entity_table[*e], &EntityDetails::next_overload,
                         entity_table[last].details().next_overload);
        entity_table.set(entity_table[last], &EntityDetails::next_overload,
                         e->index());
        entity_table.set(entity_table[*e], &EntityDetails::hidden_type,
                         entity_table[*overloads].details().hidden_type);
    } else {
        entity_table.set(entity_table[*e], &EntityDetails::next_overload,
                         index_of(introduced));
        entity_table.set(entity_table[*e], &EntityDetails::member_templates,
                         index_of(templates));
        entity_table.bind(c, name, *e);
        /* the member function templates of the base's name */
        if (introduced && entity_table[*introduced].details().member_templates)
            introduce_member_templates(
                c, function_of(e->index()),
                declared_of(
                    entity_table[*introduced].details().member_templates));
    }
    if (introduced_templates)
        introduce_member_templates(c, function_of(e->index()),
                                   *introduced_templates);
    last_declared = e;
    return AnalysisResult::WellFormed;
}

/*
 * [dcl.typedef]/1: a typedef-name declared in a member-specification (or
 * by an alias-declaration there, [dcl.typedef]/2) is a member of the class
 * ([class.mem]/3: "Members of a class are data members, member functions
 * ..., nested types, enumerators, and member templates"), with the access
 * of its declaration.  [class.mem]/20: "every member of class T that is
 * itself a type" shall have a name different from T.  A redeclaration in
 * the class ([dcl.typedef]/3 allows one at namespace scope; [class.mem]/5
 * not in a class) and attributes on it have no rules yet.
 */
AnalysisResult SemanticAnalysis::member_typedef(sema::Class c,
                                                SyntaxRef declaration,
                                                const TypedefMeaning &t,
                                                Access access)
{
    TokenIndex id = t.name;
    QualifiedType type = t.type;
    uint32_t name = tokens.identifier(id);
    if (name == c.name())
        return ill_formed_at_token(id,
                                   "every member of a class that is itself "
                                   "a type shall have a name different from "
                                   "the class",
                                   "class.mem");
    Optional<sema::Declared> hides;
    if (Optional<sema::Declared> prior = c.scope().bound(name)) {
        /* [dcl.typedef]/3: a typedef can redeclare a type's name only "in a
           given non-class scope" */
        if (entity_table[*prior].kind == Entity::Kind::TypedefName &&
            entity_table[*prior].enclosing == c)
            return ill_formed_at_token(
                id,
                "in a class scope a typedef-name cannot be redeclared (a "
                "typedef specifier can redeclare the name of a type only in "
                "a given non-class scope)",
                "dcl.typedef");
        /* [dcl.typedef]/3's class-name case: the typedef redefines "any
           class-name declared in that scope that is not also a
           typedef-name to refer to the type to which it already refers"
           (typedef struct A { } A;) */
        if (!((entity_table[*prior].kind == Entity::Kind::ClassType ||
               entity_table[*prior].kind == Entity::Kind::Enumeration) &&
              entity_table[*prior].enclosing == c && !type.cv() &&
              entity_table[*prior].type == type)) {
            if ((entity_table[*prior].kind == Entity::Kind::ClassType ||
                 entity_table[*prior].kind == Entity::Kind::Enumeration) &&
                entity_table[*prior].enclosing == c)
                return ill_formed(declaration,
                                  "a typedef redefinition of a class or "
                                  "enumeration of the scope with a different "
                                  "type",
                                  "dcl.typedef");
            return not_supported_because(
                declaration, "dcl.typedef",
                "a member typedef of an already declared name");
        }
        hides = prior;
    }
    sema::Typedef e = make_typedef_name(c, name, type);
    if (hides)
        entity_table.set(entity_table[e], &EntityDetails::hidden_type,
                         hides->index());
    entity_table[e].access = access;
    set_typedef_alignment(e, t.alignment);
    entity_table.add_declaration(e, declaration);
    last_declared = e;
    /* [dcl.typedef]/9: the first typedef-name of an unnamed class (or
       enumeration) the declaration defines is its name for linkage
       purposes, as at namespace scope (declare) */
    const struct Type &record = type_table[type.unqualified()];
    if (!type.cv() && (record.kind == Type::Kind::ClassType ||
                       record.kind == Type::Kind::Enumeration)) {
        Entity &named = entity_table[record.entity];
        if (!named.name && !named.details().linkage_name &&
            named.enclosing == c && !named.details().lambda) {
            entity_table.set(named, &EntityDetails::linkage_name, name);
            named.linkage_of_name = c.linkage_of_name();
        }
    }
    return AnalysisResult::WellFormed;
}

/*
 * [class.mfct]/1: the body of a member function defined in its class,
 * analysed as the definition's own: its declarator again, for the
 * parameters (function_body reads them), then the body.
 */
AnalysisResult SemanticAnalysis::member_function_body(sema::Class c,
                                                      SyntaxRef n)
{
    auto definition = n.function_definition();
    if (Optional<sema::Function> f = friend_defined_by(definition, c))
        return friend_function_body(c, definition, *f);
    current_declaration = definition;
    /* [basic.scope.class]/1: the declaration is in the class's scope, its
       names (a member type as the return type) found there */
    AnalysisResult r = with_value(current_scope, c, [&] {
        return member_function_definition(c, definition);
    });
    return r;
}

/*
 * [temp.inst]/4: a member function of an implicit instantiation is
 * instantiated only if used, and its being ill-formed for these arguments
 * (r %= x with a double r) is no error of the class's instantiation.  Uses
 * are not tracked yet: the body is analysed quietly and one that fails is
 * left undefined, so that no code is made for it; one that is unsupported
 * also makes a use of the function a refusal.
 */
AnalysisResult SemanticAnalysis::instantiated_member_body(
    sema::Class c, SyntaxRef n, bool used, Optional<uint32_t &> failure)
{
    /* [temp.inst]/1, /4: a member function used is instantiated, and an
       ill-formed instantiation makes the program ill-formed: its errors
       are reported (in the instantiation's context, as clang's "in
       instantiation of member function ... requested here") [impl.clang] */
    DiagnosticsSuppressedIf hush(diagnostics, !used);
    size_t unsupported_before = unsupported.size();
    /* [temp.inst]/4: a member not used is not instantiated, so what its
       body would need (a deleter's call operator, whose own body waits
       for the type to be complete) is needed only once the member is:
       kept in deferred_needs until then, as a defaulted special member's */
    ScopedValue<Optional<sema::Function>> deferring(needs_deferred_by,
                                                    needs_deferred_by);
    defer_next_body_needs = !used;
    /* (what a used member's body wants is as used) */
    quiet_member_bodies += !used;
    SourceOrder order;
    if (namespace_scope_class(c) && !templated_class(c))
        order = source_order_here();
    /* (a body that fails before it declares its function leaves no stale
       function to be marked undefined below: an earlier definition's, as
       the last one the translation unit declared) */
    last_declared = {};
    AnalysisResult r = with_value(source_order, order,
                                  [&] { return member_function_body(c, n); });
    quiet_member_bodies -= !used;
    defer_next_body_needs = false;
    /* ill-formed for these arguments (its diagnostics hushed, or a
       definition it wanted failed quietly): a use of the member is
       refused, never a call of a function without code */
    bool failed = used && r == AnalysisResult::IllFormed;
    /* [temp.inst]/4: not used, so no program's error and no refusal of this
       declaration: only a use of the member is (the record kept below) */
    bool ill_formed_unused = false;
    if (r == AnalysisResult::IllFormed && last_declared && !used) {
        r = not_supported_because(
            n, "temp.inst",
            "a member body that is ill-formed for these template arguments");
        ill_formed_unused = true;
    }
    if (r == AnalysisResult::IllFormed)
        entity_table[last_declared].defined = false;
    if (r == AnalysisResult::Unsupported && last_declared) {
        /* what the body needs is not analysed: the function is not made,
           and a use of it is a refusal (lowering), never code without
           what the body did */
        entity_table[last_declared].defined = false;
        if (unsupported.size() > unsupported_before) {
            body_failures.append(unsupported[unsupported_before]);
            entity_table.set(entity_table[last_declared],
                             &EntityDetails::unsupported_body,
                             body_failures.size());
            if (failure)
                failure.value() = body_failures.size();
            if (ill_formed_unused)
                unsupported.resize(unsupported_before);
        }
    }
    if (failed)
        return AnalysisResult::IllFormed;
    if (used && r == AnalysisResult::Unsupported)
        return r;
    return AnalysisResult::WellFormed;
}

AnalysisResult
SemanticAnalysis::member_function_definition(sema::Class c,
                                             FunctionDefinition definition)
{
    /* [ext:gnu_attributes] before it all: member_declaration took them */
    uint32_t lead = leading_gnu_attributes(definition);
    SyntaxTail tail(definition, lead);
    /* a conversion function ([class.conv.fct]): no parameters for the
       declarator to bind, its body the function-body */
    if (Optional<sema::Function> f =
            conversion_function_declared_by(c, definition)) {
        last_declared = *f;
        auto body = definition.function_body();
        if (body.deleted())
            return deleted_definition(definition, *f);
        if (!body.plain() && !body.try_handlers())
            return not_supported_because(
                definition, "dcl.fct.def.general",
                "a conversion function body that is neither plain nor deleted");
        function_parameters.clear();
        function_empty_pack = 0;
        ScopedValue in_class(defining_class, c);
        return analyse_any_function_body(definition, body);
    }
    bool constexpr_specified = false, body_virtual = false,
         body_explicit = false, body_inline = false;
    uint32_t at = 0;
    auto seq = definition.decl_specifier_seq();
    if (seq && definition.size() > leading_gnu_attributes(definition) + 2 &&
        function_specifiers_only(seq, constexpr_specified, body_virtual,
                                 body_explicit, body_inline) &&
        declares_special_member(c, definition.declarator()))
        at = 1;
    if (at || !seq) {
        /* a constructor or destructor: the one this definition declared */
        QualifiedType type = QualifiedType::make(
            type_table.fundamental(FundamentalType::Void), cv_none);
        DeclaratorMeaning m;
        function_cv = cv_none;
        function_ref = RefQualifier::None;
        in_member_declarator = true;
        reanalysing_member_declarator = true;
        /* [ext:gnu_attributes] a constructor's conditions on its
           parameters are the declaration's: these are dropped */
        ScopedValue<bool> deferral(enable_if_deferral_allowed, true);
        size_t pending = pending_enable_ifs.size();
        AnalysisResult r = with_value(defining_class, c, [&] {
            return declarator(definition, tail[at], type, m);
        });
        pending_enable_ifs.resize(pending);
        reanalysing_member_declarator = false;
        in_member_declarator = false;
        if (r != AnalysisResult::WellFormed)
            return r;
        last_declared = {};
        if (m.destructor) {
            last_declared = as_declared(destructor_of(c));
            /* (a prospective destructor not selected, select_destructor) */
            if (last_declared &&
                !declared_by(last_declared.value(), definition))
                return AnalysisResult::WellFormed;
        } else {
            for (sema::Function ctor : c.constructors())
                if (declared_by(ctor, definition))
                    last_declared = ctor;
        }
        if (!last_declared)
            return not_supported_because(
                definition, "class.ctor",
                "a special member definition that matches no declared "
                "constructor or destructor");
        return special_member_body(definition, definition.function_body());
    }
    /* [basic.scope.class]: the declarator's names are looked up in the
       class, as when its declaration was analysed (a class template's
       parameters are bound there) */
    Optional<sema::Class> saved_class = defining_class;
    defining_class = c;
    Specified s;
    placeholder_allowed = true;
    reanalysing_member_declarator = true;
    /* [basic.scope.pdecl]: what the declarator names is what was declared
       before it, not a namespace-scope name declared since (a using
       directive's second AddressRange, after the class) */
    TokenIndex before = lookup_horizon;
    if (!before)
        before = definition.first_token();
    ScopedValue<TokenIndex> declared_before(lookup_horizon, before);
    AnalysisResult r = with_value(virtual_allowed, true, [&] {
        return decl_specifier_seq(seq, s, false);
    });
    QualifiedType type = s.type;
    DeclaratorMeaning m;
    if (r == AnalysisResult::WellFormed) {
        function_cv = cv_none;
        function_ref = RefQualifier::None;
        in_member_declarator = true;
        r = declarator(definition, definition.declarator(), type, m);
        in_member_declarator = false;
        if (r == AnalysisResult::WellFormed)
            r = misplaced_function_qualifiers(definition, type, true);
    }
    reanalysing_member_declarator = false;
    defining_class = saved_class;
    if (r != AnalysisResult::WellFormed)
        return r;
    /* the function of the name this definition declared (one of an
       overload set): c's own.  The chain goes on into the functions a
       using-declaration brought from a base ([namespace.udecl]/1), and a
       base that is another specialization of the same template has
       functions this definition declared too (M<0, A, B> with using
       M<1, B>::operator=: LLVM's PointerUnion, whose operator=(A) was
       never defined) */
    last_declared = {};
    for (sema::Declared o :
         overloads_of(entity_table.find(c, tokens.identifier(m.id))))
        if (entity_table[o].enclosing == c &&
            declared_by(declared_of(o), definition))
            last_declared = o;
    /* (a definition dropped as a member declared twice,
       member_declared_twice: no function of its own) */
    if (!last_declared)
        for (SyntaxRef dropped : dropped_members)
            if (dropped == definition)
                return AnalysisResult::WellFormed;
    if (!last_declared)
        return not_supported_because(
            definition, "class.mfct",
            "a member function definition that matches no declaration");
    /* the function-body after any virt-specifier-seq */
    auto body = definition.function_body();
    if (body.deleted())
        return deleted_definition(definition, last_declared_function());
    if (body.defaulted()) {
        /* [class.compare.default]: the member operator== / operator<=>
           member_declarators declared */
        const sema::Function fn = last_declared_function();
        ScopedValue<Optional<sema::Class>> compared(defaulted_comparison, c);
        VTRY(br, analyse_function_body(definition, body));
        /* [class.spaceship]/3: a defaulted operator<=> implicitly declares a
           defaulted operator== if the class does not declare one */
        /* (declared when the body was put off, or now; defined here) */
        if (Optional<sema::Function> eq = implicit_member_equality(c, fn)) {
            last_declared = *eq;
            VTRY(eq_r, analyse_function_body(definition, body));
        }
        return AnalysisResult::WellFormed;
    }
    if (!body.plain() && !body.try_handlers())
        return not_supported_because(definition, "dcl.fct.def.general",
                                     "a member function body that is neither "
                                     "plain, deleted nor defaulted");
    return analyse_any_function_body(definition, body);
}

/*
 * [class.compare.default]/5, [class.spaceship]/3: the operator== a defaulted
 * member operator<=> f of class c implicitly declares, where c declares none:
 * made at the first call, returned again while it has no definition (the
 * defaulted <=> body that defines it may wait, a CRTP base's for the end of
 * the translation unit); 0 when c declares its own == or it is defined.
 */
Optional<sema::Function>
SemanticAnalysis::implicit_member_equality(sema::Class c, sema::Function fn)
{
    if (entity_table[fn].details().implemented !=
        PreprocessingOpOrPunc::Spaceship)
        return {};
    uint32_t eq_name = operator_name(PreprocessingOpOrPunc::EqualEqual);
    if (Optional<sema::Declared> prior = c.scope().bound(eq_name)) {
        const Entity &p = entity_table[*prior];
        if (p.implicit && p.kind == Entity::Kind::Function && !p.definition &&
            p.details().implemented == PreprocessingOpOrPunc::EqualEqual)
            return function_or_none(prior->index());
        return {};
    }
    TypeIndex fn_t = fn.type().unqualified();
    const struct Type &ft = type_table[fn_t];
    OwnedArray<QualifiedType> params;
    for (uint32_t i = 0; i < ft.parameter_count; i++)
        params.append(type_table.parameters(fn_t)[i]);
    TypeIndex eq_type = type_table.function(
        QualifiedType::make(type_table.fundamental(FundamentalType::Bool),
                            cv_none),
        {params.data(), params.size()}, false);
    const sema::FunctionDeclaration eq = new_function(eq_name, c);
    entity_table.bind(c, eq_name, eq);
    eq.declare_type(QualifiedType::make(eq_type, cv_none));
    eq.declare_nonstatic_member(entity_table[fn].member_cv,
                                entity_table[fn].member_ref);
    eq.define_implicitly();
    entity_table[eq].constexpr_ = fn.constexpr_function();
    entity_table[eq].constexpr_implicit = entity_table[fn].constexpr_implicit;
    eq.declare_operator(PreprocessingOpOrPunc::EqualEqual);
    eq.declare_exceptions(entity_table[fn].exceptions);
    return function_or_none(eq);
}

/* the constraint-expression of a member declaration's or definition's
   trailing requires-clause, or none */
SyntaxElement
SemanticAnalysis::member_requires_clause(SyntaxElement declaration)
{
    for (SyntaxElement part : declaration.elements())
        for (SyntaxElement item : part.items(SyntaxKind::MemberDeclaratorList))
            if (RequiresClause clause = item.requires_clause())
                if (auto written = clause.clause())
                    return written.constraint();
    return {};
}

/*
 * [dcl.meaning]/1: "When the declarator-id is qualified, the declaration
 * shall refer to a previously declared member of the class or namespace to
 * which the qualifier refers ... and the member shall not merely have been
 * introduced by a using-declaration in the scope of the class or namespace
 * nominated by the nested-name-specifier of the declarator-id."  A member
 * function of class `qualifier` defined outside its class ([class.mfct]/2:
 * "A member function definition that appears outside of the class
 * definition shall appear in a namespace scope enclosing the class
 * definition").
 */
AnalysisResult SemanticAnalysis::member_redeclaration(
    SyntaxRef declaration, TokenIndex id, sema::Class qualifier,
    QualifiedType type, const Specified &s, ExceptionSpecification exceptions,
    bool definition)
{
    last_declared = {};
    if (at_block_scope() || function_state.active)
        return not_supported_because(
            declaration, "class.mfct",
            "an out-of-class member definition at block scope");
    if (type_table[type.unqualified()].kind != Type::Kind::Function)
        /* (init_declarator analyses a static data member's definition) */
        return not_supported_because(
            declaration, "class.static.data",
            "an out-of-class redeclaration that is not of function type");
    /* [class.static]/1 with [dcl.stc]: static is the in-class
       declaration's alone */
    if (s.static_)
        return ill_formed(declaration,
                          "'static' can only be specified inside the class "
                          "definition",
                          "class.static");
    if (s.typedef_)
        return ill_formed(declaration,
                          "a typedef declarator cannot be qualified",
                          "dcl.meaning");
    auto e = qualifier.scope().bound(tokens.identifier(id));
    /* [dcl.meaning]/1: a name the class does not declare at all (nor a
       declaration not parsed may) is no previously declared member */
    if (!e && qualifier.defined() &&
        !unparsed_may_declare_in(tokens.identifier(id), qualifier))
        return ill_formed_at_token(id,
                                   "when the declarator-id is qualified, the "
                                   "declaration shall refer to a previously "
                                   "declared member of the class",
                                   "dcl.meaning");
    /* [class.mfct]/2: "Except for member function definitions that
       appear outside of a class definition, and except for explicit
       specializations ... a member function shall not be redeclared" */
    if (!definition && !s.extern_ && !specialization_declarator &&
        !specialized_member && e &&
        entity_table[e].kind == Entity::Kind::Function &&
        !qualifier.instantiated())
        return ill_formed(declaration,
                          "an out-of-class declaration of a member function "
                          "must be a definition",
                          "class.mfct");
    if (!definition || s.extern_)
        return not_supported_because(
            declaration, "class.mfct",
            "an out-of-class member function that is no definition or is "
            "extern");
    if (e && entity_table[e].kind == Entity::Kind::None)
        return not_supported_because(declaration, "over",
                                     "an out-of-class definition of a name "
                                     "whose declaration was not analysed");
    /* [dcl.meaning]/1: the member function of the set it declares again */
    Optional<sema::Declared> o;
    if (s.constexpr_ &&
        tokens.files.behavior.edition < StandardEdition::Cplusplus14) {
        /* C++11 [dcl.constexpr]/8: the in-class declaration's constexpr
           made it const; the definition's own constexpr does as well (a
           static member function is not) */
        if (Optional<sema::Function> same =
                overload_of_type(e, type, function_cv | cv_const, function_ref))
            o = same.value();
        if (o && entity_table[*o].nonstatic_member)
            function_cv |= cv_const;
        else
            o = {};
    }
    if (!o)
        if (Optional<sema::Function> same =
                overload_of_type(e, type, function_cv, function_ref))
            o = same.value();
    /* an explicit specialization's member, the most constrained of its
       type (specialized_member) */
    if (o && specialized_member &&
        entity_table[specialized_member].enclosing == qualifier &&
        entity_table[specialized_member].type == type &&
        entity_table[specialized_member].has_qualifiers(function_cv,
                                                        function_ref))
        o = declared_of(index_of(specialized_member));
    /* [over.load]/2, [temp.over.link]: of the members that differ in their
       trailing requires-clauses, the one with the definition's */
    if (SyntaxElement own = member_requires_clause(declaration)) {
        bool constrained = false, matched = false;
        for (sema::Declared f : overloads_of(o)) {
            if (entity_table[f].enclosing != qualifier)
                break;
            if (entity_table[f].type != type ||
                !entity_table[f].has_qualifiers(function_cv, function_ref) ||
                !entity_table[f].first_declaration)
                continue;
            SyntaxElement its = member_requires_clause(
                entity_table.declaration(entity_table[f].first_declaration)
                    .node);
            OwnedArray<SyntaxRef> unnamed;
            if (its && !own.is_token() && !its.is_token() &&
                same_constraint_tokens(own, its, unnamed, unnamed)) {
                o = f;
                matched = true;
                break;
            }
            if (its)
                constrained = true;
        }
        if (constrained && !matched)
            return not_supported_because(
                declaration, "temp.over.link",
                "a definition whose requires-clause is not written as a "
                "declaration's");
    }
    if (o)
        e = o;
    /* (a member a declaration not parsed may declare is not judged) */
    if (!e && unparsed_may_declare_in(tokens.identifier(id), qualifier))
        return not_supported_because(declaration, "dcl.meaning",
                                     "an out-of-class definition of a name a "
                                     "declaration not parsed may declare");
    if (!e || entity_table[e].kind != Entity::Kind::Function ||
        !(entity_table[e].type == type) ||
        !entity_table[e].has_qualifiers(function_cv, function_ref))
        return ill_formed_at_token(id,
                                   "when the declarator-id is qualified, the "
                                   "declaration shall refer to a previously "
                                   "declared member of the class",
                                   "dcl.meaning");
    return defines_member(declaration, id, function_of(index_of(e)),
                          resolved_exceptions(exceptions, type, s.gnu_flags),
                          s.constexpr_, s.inline_);
}

/* [class.mfct]/2: declaration, at id, defines outside its class the member
   function e declared in it */
AnalysisResult SemanticAnalysis::defines_member(
    SyntaxRef declaration, TokenIndex id, sema::Function e,
    ExceptionSpecification exceptions, bool constexpr_specified,
    bool inline_specified)
{
    VTRY(r, constexpr_redeclaration(id, e, constexpr_specified));
    VTRY(compatible, compatible_exceptions(id, e, exceptions));
    /* [basic.def.odr]/1 */
    if (e.defined())
        return ill_formed_at_token(id,
                                   "no translation unit shall contain more "
                                   "than one definition of any function",
                                   "basic.def.odr");
    entity_table[e].defined = true;
    if (inline_specified)
        entity_table[e].inline_ = true;
    entity_table.add_declaration(e, declaration);
    last_declared = e;
    return AnalysisResult::WellFormed;
}

/*
 * [class.static.data]/4: "If a non-volatile non-inline const static data
 * member is of integral or enumeration type, its declaration in the class
 * definition can specify a brace-or-equal-initializer in which every
 * initializer-clause that is an assignment-expression is a constant
 * expression ([expr.const]).  The member shall still be defined in a
 * namespace scope if it is odr-used in the program and the namespace scope
 * definition shall not contain an initializer."  [expr.const]/3: such a
 * member is usable in constant expressions.  An inline or constexpr one
 * (an inline variable, R9) is not analysed.
 */
AnalysisResult SemanticAnalysis::static_member_initializer(SyntaxRef declarator,
                                                           sema::Variable e,
                                                           SyntaxElement init,
                                                           const Specified &s)
{
    QualifiedType type = e.type();
    InitializedValue value;
    value.evaluation = Constness::Unknown;
    value.value = 0;
    bool deduced = false;
    if (Optional<sema::Declared> named = placeholder_class_template(type)) {
        /* [dcl.type.class.deduct]/1: class template argument deduction for a
           static data member with an in-class initializer. */
        TemplateRef ct = class_template_for_deduction(named);
        if (ct && !function_templates[ct].is_alias && !init.is_token()) {
            Optional<sema::Declared> deduced_c;
            AnalysisResult cr = deduced_class(init, ct, deduced_c);
            if (cr != AnalysisResult::WellFormed)
                return cr;
            if (deduced_c) {
                type = add_cv(entity_table[deduced_c].type, type.cv());
                entity_table[e].type = type;
                if (!declared_names.empty() &&
                    declared_names.back().entity == e)
                    declared_names.back().type = type;
            }
        }
    }
    if (contains_placeholder(type)) {
        AnalysisResult r = with_value(declaration_deduced, {}, [&] {
            return deduced_initializer(init, e, type, value);
        });
        if (r != AnalysisResult::WellFormed)
            return r;
        if (!declared_names.empty() && declared_names.back().entity == e)
            declared_names.back().type = type;
        deduced = true;
    }
    Qualifiers cv = cv_of(type_table, type);
    const struct Type record = type_table[type.unqualified()];
    /* [class.static.data]/4: integral or enumeration type;
       [dcl.constexpr]/1: a static constexpr data member of floating-point
       type is implicitly inline and may have an in-class initializer */
    const bool integral_or_enumeration =
        record.kind == Type::Kind::Enumeration ||
        (record.kind == Type::Kind::Fundamental && is_integral(type));
    /* [ext:gnu_static_float_init] before C++11 a const static data member
       of floating-point type may have a constant in-class initializer
       (-Wgnu-static-float-init); since C++11 clang's error by default
       "requires 'constexpr' specifier" (-Wstatic-float-init) */
    const bool gnu_floating = !s.constexpr_ && !s.inline_ && cv.has(cv_const) &&
                              !cv.has(cv_volatile) &&
                              record.kind == Type::Kind::Fundamental &&
                              is_floating(type);
    AnalysisResult float_extension = AnalysisResult::WellFormed;
    if (gnu_floating &&
        tokens.files.behavior.has(LanguageFeature::RvalueReferences))
        float_extension = recoverable_extension_used(
            DiagnosticId::SemaStaticFloatInit, declarator.first_token());
    else if (gnu_floating)
        float_extension = recoverable_extension_used(
            DiagnosticId::SemaGnuStaticFloatInit, declarator.first_token());
    if (float_extension != AnalysisResult::WellFormed)
        return float_extension;
    const bool constexpr_floating = (s.constexpr_ || gnu_floating) &&
                                    record.kind == Type::Kind::Fundamental &&
                                    is_floating(type);
    /* (and of a literal class, array or pointer type: [dcl.constexpr]/10,
       the value the evaluator's as a constexpr variable's) */
    const bool constexpr_class =
        s.constexpr_ && (record.kind == Type::Kind::ClassType ||
                         record.kind == Type::Kind::Array ||
                         record.kind == Type::Kind::Pointer ||
                         record.kind == Type::Kind::PointerToMember);
    /* std::nullptr_t, a scalar type ([basic.types]/9) */
    const bool constexpr_null =
        s.constexpr_ && fundamental_of(type) == FundamentalType::StdNullptrT;
    const bool constexpr_reference =
        s.constexpr_ && (record.kind == Type::Kind::LvalueReference ||
                         record.kind == Type::Kind::RvalueReference);
    /* [expr.const]/3: until the initializer is analysed (and if analysis
       has no rules for it) whether a member that may be usable in constant
       expressions is one, and its value, are unknown: a later member's
       initializer that names it is not thereby not a constant expression */
    if (s.constexpr_ ||
        (cv.has(cv_const) && !cv.has(cv_volatile) && integral_or_enumeration))
        entity_table[e].usable = Constness::Unknown;
    const bool dynamic_inline =
        s.inline_ && !s.constexpr_ &&
        !(cv.has(cv_const) && !cv.has(cv_volatile) && integral_or_enumeration);
    if (dynamic_inline) {
        if (!deduced) {
            QualifiedType before = type;
            VTRY(r, initializer(init, type, value));
            if (!(before == type)) {
                /* [dcl.array]/7: an array of unknown bound completed by its
                   initializer */
                entity_table[e].type = type;
                if (!declared_names.empty() &&
                    declared_names.back().entity == e)
                    declared_names.back().type = type;
            }
        }
        if (entity_table[e].constinit_) {
            VTRY(r, constant_initialized(declarator, e.type(), value));
        } else {
            constant_construction(e, e.type(), value);
        }
        Entity &x = entity_table[e];
        x.definition = value.node;
        x.inline_ = true;
        x.defined = true;
        return AnalysisResult::WellFormed;
    }
    /* [class.static.data]/4 with [class.static.data]/3: only a const
       member (or an inline one, above) of integral or enumeration type has
       an in-class initializer (clang's "non-const static data member must
       be initialized out of line") */
    if (!constexpr_reference && !s.constexpr_ && !s.inline_ &&
        !cv.has(cv_const))
        return ill_formed(declarator,
                          "a non-const static data member shall be "
                          "initialized out of line",
                          "class.static.data");
    /* [class.static.data]/4: a const member not constexpr has an in-class
       initializer only of integral or enumeration type (clang's "must be
       initialized out of line"; a floating one is GNU's, above) */
    bool floating = record.kind == Type::Kind::Fundamental && is_floating(type);
    if (!s.constexpr_ && !s.inline_ && !integral_or_enumeration && !floating)
        return ill_formed(declarator,
                          "a static data member of this type shall be "
                          "initialized out of line",
                          "class.static.data");
    /* (a const volatile one is C++98's only: [class.static.data]/4 since
       C++11 asks for a constexpr, which a volatile one cannot be) */
    if (!s.constexpr_ && !s.inline_ && cv.has(cv_volatile) &&
        tokens.files.behavior.has(LanguageFeature::RvalueReferences))
        return ill_formed(declarator,
                          "a static const volatile data member shall be "
                          "initialized out of line",
                          "class.static.data");
    /* (C++98's const volatile integral member: its initializer is a
       constant expression, the member none, [expr.const]/2's read of a
       volatile glvalue) */
    bool volatile_constant = cv.has(cv_volatile) && integral_or_enumeration &&
                             !s.constexpr_ && !s.inline_;
    if (!constexpr_reference &&
        (!cv.has(cv_const) || (cv.has(cv_volatile) && !volatile_constant) ||
         (!integral_or_enumeration && !constexpr_floating && !constexpr_class &&
          !constexpr_null)))
        return not_supported_because(
            declarator, "class.static.data",
            "an in-class initializer of a static data member of a non-const, "
            "volatile or unhandled type");
    AnalysisResult r = AnalysisResult::WellFormed;
    bool wide = false;
    /* [class.static.data]/4: a scalar's in-class initializer is a constant
       expression, its value folded below: its temporaries live only in
       the constant evaluation (constant_only), as a static_assert's */
    const bool constant_scalar = integral_or_enumeration || constexpr_floating;
    unsigned temporaries_before = constant_only_temporaries;
    if (!deduced) {
        QualifiedType before = type;
        ScopedValue<unsigned> constant_initializer(
            constant_only,
            constant_only + static_cast<unsigned>(constant_scalar));
        VTRY_SET(r, initializer(init, type, value));
        if (!(before == type)) {
            /* [dcl.array]/7: an array of unknown bound completed by its
               initializer */
            entity_table[e].type = type;
            if (!declared_names.empty() && declared_names.back().entity == e)
                declared_names.back().type = type;
        }
    }
    /* [expr.const]/5: an initializer that calls a function (a constexpr
       function, or a builtin clang evaluates) is the evaluator's */
    /* (an array initialized by a string literal is constant as written,
       [dcl.init.string]; the evaluator does not model the literal) */
    bool literal_array =
        record.kind == Type::Kind::Array && value.node &&
        value.evaluation == Constness::Constant &&
        semantics[value.node].kind != SemanticNode::Kind::InitializerList;
    if (constexpr_reference) {
        if (value.evaluation == Constness::Unknown && value.node)
            value.evaluation = evaluate_reference_binding(value.node);
    } else if (constexpr_class && value.node && !literal_array) {
        SemanticIndex data = {};
        Constness c =
            evaluate_variable(type, value.node, semantics[value.node].at, data);
        if (c == Constness::Unknown)
            return not_supported_because(
                declarator, "expr.const",
                "a static data member initializer that could not be evaluated");
        value.evaluation = c;
        if (data)
            value.node = data;
    } else if (value.evaluation == Constness::Unknown && value.node &&
               keep_wide_value(e, value.node)) {
        /* (a 128-bit value: the evaluator's, the initializer as written) */
        wide = true;
    } else if (value.evaluation == Constness::Unknown && value.node) {
        ConstantValue v;
        bool constant = false;
        VTRY_SET(r, evaluate_constant(declarator, value.node, v, constant));
        if (constant) {
            ExpressionMeaning folded;
            folded.type = semantics[value.node].type;
            folded.category = ValueCategory::Prvalue;
            evaluated_meaning(folded, v);
            value.node = expression_node(SemanticNode::Kind::Constant, folded,
                                         semantics[value.node].at);
            value.evaluation = Constness::Constant;
            value.value = folded.value;
        } else {
            value.evaluation = Constness::NotConstant;
        }
    }
    if (constant_only_temporaries != temporaries_before && value.node &&
        semantics[value.node].kind != SemanticNode::Kind::Constant)
        /* (a 128-bit value lowered as written, with the temporaries
           constant_only let through; or one the evaluator calls not
           constant, which may be an error of ours) */
        return not_supported_because(
            declarator, "class.temporary",
            "a static data member initializer with temporaries that is not "
            "folded");
    if (value.evaluation == Constness::NotConstant) {
        const char *rule =
            "every initializer-clause of a static data member's in-class "
            "initializer shall be a constant expression";
        /* [impl.clang] an instantiation's enumeration value out of range
           leaves the class usable */
        if (instantiation_depth && type_table[e.type().unqualified()].kind ==
                                       Type::Kind::Enumeration) {
            /* the template's error, not the declaration's that needs the
               specialization */
            bool recovered = analysing && analysing->recovered;
            AnalysisResult reported = recovered_error_at(
                declarator.first_token(), rule, "class.static.data");
            if (analysing)
                analysing->recovered = recovered;
            return reported;
        }
        return ill_formed(declarator, rule, "class.static.data");
    }
    if (value.evaluation != Constness::Constant && !wide)
        return not_supported_because(
            declarator, "expr.const",
            "a static data member initializer not established to be constant");
    Entity &x = entity_table[e];
    if (!wide) {
        x.usable = Constness::Constant;
        if (volatile_constant)
            x.usable = Constness::NotConstant;
        x.value = value.value;
    }
    x.definition = value.node;
    if (constexpr_reference && !x.gnu_flags.has(GnuFlag::Weak)) {
        SemanticIndex bound = value.node;
        if (bound && semantics[bound].kind == SemanticNode::Kind::BindReference)
            bound = semantics[bound]
                        .as<SemanticNode::Kind::BindReference>()
                        .operand();
        if (bound && semantics[bound].kind == SemanticNode::Kind::Entity) {
            const Entity &r2 = entity_table[semantics[bound].declared_a()];
            if (((r2.kind == Entity::Kind::Variable && !r2.automatic &&
                  !r2.c11_thread_local) ||
                 r2.kind == Entity::Kind::Function) &&
                type_table[r2.type.unqualified()].kind !=
                    Type::Kind::LvalueReference &&
                type_table[r2.type.unqualified()].kind !=
                    Type::Kind::RvalueReference)
                entity_table.set(x, &EntityDetails::constant_referent,
                                 semantics[bound].entity_a());
        }
    }
    if (s.constexpr_ || s.inline_) {
        /* [dcl.inline]/1 (C++17): "A function or static data member
           declared with the constexpr specifier is implicitly an inline
           function or variable"; this declaration (of it or of an inline
           one) is its definition ([basic.def]/2.3), and an odr-use emits it
           (COMDAT, [impl.clang] as clang) */
        x.constexpr_ = s.constexpr_;
        /* before C++17 it is not inline: the declaration in the class is not
           a definition, as for a const integral member ([class.static.data]/3,
           C++14) */
        if (s.inline_ ||
            tokens.files.behavior.edition >= StandardEdition::Cplusplus17) {
            x.inline_ = true;
            x.defined = true;
        }
    }
    return AnalysisResult::WellFormed;
}

/*
 * [class.static.data]/3: "The definition for a static data
 * member that is not defined inline in the class definition shall appear
 * in a namespace scope enclosing the member's class definition.  In the
 * definition at namespace scope, the name of the static data member shall
 * be qualified by its class name using the :: operator."  The declaration
 * refers to the member declared in the class ([dcl.meaning]/1), with its
 * type (an array's bound may be given here, [dcl.array]/8).
 */
AnalysisResult SemanticAnalysis::static_member_definition(
    SyntaxRef declaration, TokenIndex id, sema::Class qualifier,
    QualifiedType type, const Specified &s, bool definition,
    Optional<sema::Declared> &declared_entity)
{
    declared_entity = {};
    if (at_block_scope() || function_state.active)
        return not_supported_because(
            declaration, "class.static.data",
            "a static data member definition at block scope");
    if (s.typedef_)
        return not_supported_because(
            declaration, "class.static.data",
            "a typedef definition of a static data member");
    /* [dcl.inline]/6 and [class.static.data]/3: an inline or constexpr
       definition makes it an inline variable (C++17); before, a constexpr
       one is a definition as any other ([dcl.constexpr]/1, C++11) */
    bool inline_variable =
        s.inline_ || (s.constexpr_ && tokens.files.behavior.edition >=
                                          StandardEdition::Cplusplus17);
    if (s.inline_ &&
        tokens.files.behavior.edition < StandardEdition::Cplusplus17)
        return not_supported_because(
            declaration, "class.static.data",
            "an inline static data member definition before C++17");
    /* static or extern on the definition: clang's error */
    if (s.static_ || s.extern_)
        return ill_formed(
            declaration,
            "a static data member definition declared static or extern",
            "class.static.data");
    auto e = qualifier.scope().bound(tokens.identifier(id));
    if (e && entity_table[e].kind == Entity::Kind::None)
        return not_supported_because(declaration, "class.static.data",
                                     "a static data member definition of a "
                                     "name whose declaration was not analysed");
    /* [basic.link]/11: "declarations for an array object can specify
       array types that differ by the presence or absence of a major array
       bound" */
    bool same_type = false;
    if (e) {
        const struct Type &x = type_table[entity_table[e].type.unqualified()];
        const struct Type &y = type_table[type.unqualified()];
        same_type =
            entity_table[e].type == type ||
            (x.kind == Type::Kind::Array && y.kind == Type::Kind::Array &&
             x.operand == y.operand && x.bound_known != y.bound_known &&
             entity_table[e].type.cv() == type.cv());
    }
    if (!e || entity_table[e].kind != Entity::Kind::Variable ||
        entity_table[e].nonstatic_member || !same_type)
        return ill_formed_at_token(id,
                                   "when the declarator-id is qualified, the "
                                   "declaration shall refer to a previously "
                                   "declared member of the class",
                                   "dcl.meaning");
    if (type_table[type.unqualified()].kind == Type::Kind::Array &&
        type_table[type.unqualified()].bound_known)
        entity_table[e].type = type;
    /* ([temp.expl.spec]/14: not a definition) */
    if (!specialization_declares_member) {
        /* [basic.def.odr]/1 */
        if (entity_table[e].defined)
            return ill_formed_at_token(id,
                                       "no translation unit shall contain "
                                       "more than one definition of any "
                                       "variable",
                                       "basic.def.odr");
        /* [basic.def]/2: a declaration of it outside the class is a
           definition (it has no extern) */
        entity_table[e].defined = true;
        if (inline_variable)
            entity_table[e].inline_ = true;
        entity_table[e].constexpr_ |= s.constexpr_;
    }
    entity_table.add_declaration(index_of(e), declaration);
    /* the specialization is a declaration of its own, not a redeclaration
       of the template's member: its chain starts here */
    if (specialization_declares_member)
        entity_table[e].first_declaration = entity_table[e].last_declaration;
    declared_entity = e;
    declare_name(declaration, e.value(), id, type, declarations_claimable);
    return AnalysisResult::WellFormed;
}

/*
 *     virt-specifier-seq:
 *         virt-specifier
 *         virt-specifier-seq virt-specifier
 *     virt-specifier:
 *         override
 *         final
 *
 * One virt-specifier is its token; more, or [ext:gnu_attributes] after
 * them (not applied), are a virt-specifier-seq node.
 */
bool SemanticAnalysis::virt_specifier(SyntaxElement d, bool &override_,
                                      bool &final_) const
{
    auto one = [&](SyntaxElement t) {
        if (!t.is_identifier())
            return false;
        OwnedBuffer spelled;
        tokens.spelling(t.token(), spelled.get());
        if (spelled.size() == 8 && !memcmp(spelled.data(), "override", 8)) {
            override_ = true;
            return true;
        }
        if (spelled.size() == 5 && !memcmp(spelled.data(), "final", 5)) {
            final_ = true;
            return true;
        }
        /* [impl.clang] Microsoft's sealed (the parser takes it only there) */
        if (spelled.size() == 6 && !memcmp(spelled.data(), "sealed", 6)) {
            final_ = true;
            return true;
        }
        return false;
    };
    if (d.is_token())
        return one(d);
    if (!d.is(SyntaxKind::VirtSpecifierSeq))
        return false;
    for (auto t : d.elements())
        if (!t.is(SyntaxKind::GnuAttributeSpecifier) && !one(t))
            return false;
    return true;
}

/* a class-head's class-head-name (or what is in its place), after the
   class-key and alignment-specifiers; none in an unnamed class's */
SyntaxElement SemanticAnalysis::class_head_name(SyntaxRef head) const
{
    for (auto c : head.elements(1)) {
        if (c.is(SyntaxKind::AlignmentSpecifier) ||
            class_head_attributes_without_effect(c) ||
            (c.is_node() && gnu_or_without_effect(c)))
            continue;
        if (!alignment_attribute_seq(c))
            return c;
    }
    return {};
}

/*
 * [dcl.align]/2: "When the alignment-specifier is of the form alignas(
 * constant-expression ): the constant-expression shall be an integral
 * constant expression; if the constant expression does not evaluate to an
 * alignment value, or evaluates to an extended alignment and the
 * implementation does not support that alignment in the context of the
 * declaration, the program is ill-formed."  /3: "An alignment-specifier of
 * the form alignas( type-id ) has the same effect as alignas(alignof(
 * type-id ))."  /4: zero has no effect.  A pack expansion: no rules yet.
 */
AnalysisResult SemanticAnalysis::alignment_specifier(AlignmentSpecifier n,
                                                     uint64_t &alignment)
{
    alignment = 0;
    if (n.size() != 4)
        return not_supported_because(n, "dcl.align",
                                     "an alignas specifier of an unhandled "
                                     "form, such as a pack expansion");
    SyntaxElement operand = n.plain().operand();
    if (operand.is(SyntaxKind::TypeId)) {
        VTRY_VALUE(t, type_id(operand));
        const struct Type &record = type_table[t.unqualified()];
        if (record.kind == Type::Kind::Function ||
            (record.kind == Type::Kind::Array && !record.bound_known))
            return not_supported_because(
                n, "dcl.align",
                "alignas of a function type or an array of unknown bound");
        alignment = alignment_of_type(t);
        /* an incomplete type, void: not known */
        if (!alignment)
            return not_supported_because(
                n, "dcl.align", "alignas of a type with unknown alignment");
        return AnalysisResult::WellFormed;
    }
    ExpressionMeaning e;
    VTRY(r, expression(operand, e));
    /* [expr.const]/8: a class object is contextually implicitly converted */
    if (type_table[e.type.unqualified()].kind == Type::Kind::ClassType) {
        VTRY_SET(r, switch_class_condition(n, e));
    }
    /* [expr.const]/8: "An integral constant expression is an expression of
       integral or unscoped enumeration type, implicitly converted to a
       prvalue": a constexpr variable's value, an enumerator's promoted */
    VTRY_SET(r, operand_value(n, e));
    promote_enumeration(e);
    if (!is_integral(e.type) || e.category != ValueCategory::Prvalue)
        return not_supported_because(
            n, "dcl.align",
            "an alignas operand that is not an integral prvalue");
    bool constant = false;
    VTRY_SET(r, constant_expression(n, e, constant));
    if (!constant)
        return not_supported_because(
            n, "dcl.align",
            "an alignas operand not established to be constant");
    alignment = e.value;
    /* [basic.align]/4: "Every alignment value shall be a non-negative
       integral power of two"; clang's limit 2^29 */
    if (std::popcount(alignment) > 1)
        return ill_formed(n, "an alignment shall be a power of two",
                          "dcl.align");
    /* clang: "requested alignment must be 4294967296 bytes or smaller"
       (Linux); the entities keep 32 bits of alignment */
    if (alignment > (static_cast<uint64_t>(1) << 32))
        return ill_formed(n, "the requested alignment is too large",
                          "dcl.align");
    if (alignment > (static_cast<uint64_t>(1) << 31))
        return not_supported_because(n, "dcl.align", "an alignment above 2^31");
    return AnalysisResult::WellFormed;
}

/* class c's members one range of class_members again, at its end, after
   a class whose analysis began within c's (a nested or local class, a
   specialization instantiated) added its own after c's so far */
void SemanticAnalysis::make_members_contiguous(sema::Class c)
{
    const Entity &x = entity_table[c];
    if (x.first_member + x.member_count == class_members.size())
        return;
    auto first = class_members.size();
    uint32_t old_first = x.first_member, count = x.member_count;
    for (auto &member : class_members.run(old_first, count))
        class_members.append(member);
    entity_table[c].first_member = first;
}

/* [class.mem]/5: "A member shall not be declared twice in the
   member-specification": ([impl.clang] the second declaration is dropped
   and the class goes on, outside an instantiation) */
AnalysisResult SemanticAnalysis::member_declared_twice(SyntaxRef declaration,
                                                       TokenIndex id)
{
    const char *rule =
        "a member shall not be declared twice in the member-specification";
    if (instantiation_depth || substituting)
        return ill_formed_at_token(id, rule, "class.mem");
    dropped_members.append(declaration);
    return recovered_error_at(id, rule, "class.mem");
}

} // namespace cplusplus
