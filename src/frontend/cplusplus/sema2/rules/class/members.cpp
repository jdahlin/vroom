/*
 * members.cpp: [class.mem], [class.bit] a class definition's
 * member-declarations.
 */
#include "../basic/function-name.h"
#include "../template/unexpanded-packs.h"
#include "../basic/linkage.h"
#include "anonymous-unions.h"
#include "bit-fields.h"
#include "deferred-members.h"
#include "../template/constraint-expressions.h"
#include "../template/implied-checks.h"
#include "abstract-classes.h"
#include "friends.h"
#include "local-class.h"
#include "../declaration/declarations.h"
#include "../basic/allocation-functions.h"
#include "../template/specializations.h"
#include "../template/template-declaration.h"
#include "../template/templates.h"
#include "../../context/expression-nodes.h"
#include "../basic/qualified-lookup.h"
#include "../initialization/initialization.h"
#include "../expression/expressions.h"
#include "members.h"
#include "special-members.h"
#include "virtual-functions.h"
#include "../declaration/enumerations.h"
#include "../declaration/function-definition.h"
#include "../declaration/functions.h"
#include "../declaration/operator-function.h"
#include "../declaration/static-assert.h"
#include "../declaration/using-declaration.h"
#include "../declaration/variables.h"
#include "../basic/available.h"

namespace cplusplus::sema2
{

static Checked bit_field_effects(Context &context,
                                 const AttributeEffects &effects);
/* [dcl.stc]/5, /8: a member's (false: refused or ill-formed) */
static Checked member_storage(Context &context, StorageClassSpecifier storage,
                              bool function);

/*
 * [class.mem]/1:
 *
 *     member-specification:
 *         member-declaration member-specification_opt
 *         access-specifier ':' member-specification_opt
 *
 * (the parse gives a member function's function-definition in place of
 * its member-declaration; access is not checked yet, but recorded of the
 * data members, for the properties of [class.prop])
 */
void MemberRules::member_specification(syntax::MemberSpecification written,
                                       ScratchFrame<MemberFunctionBody> *bodies)
{
    Class defined = *context.scope().owner()->as_class();
    /* [class.access]/2: "Members of a class defined with the keyword class
       are private by default.  Members of a class defined with the
       keywords struct or union are public by default." */
    MemberAccess access = MemberAccess::Public;
    if (defined.key() == ClassKey::Class)
        access = MemberAccess::Private;
    bool access_written = false;
    for (SyntaxElement item : syntax::member_specification_items(written)) {
        SyntaxElement e = item;
        /* [ext:gnu_extension_keyword]: the member-declaration alone */
        while (!e.is_token() && GnuExtensionDeclaration::accepts(e.kind()))
            e = syntax::extended(e);
        /* (a syntax error, reported by the parse: a member is missing) */
        if (e.is(SyntaxKind::Erroneous)) {
            context.lose_member(defined);
            continue;
        }
        /* (an access-specifier and its colon) */
        if (e.is_token()) {
            access_written = true;
            switch (e.keyword()) {
            case StandardKeyword::Public:
                access = MemberAccess::Public;
                break;
            case StandardKeyword::Protected:
                access = MemberAccess::Protected;
                break;
            case StandardKeyword::Private:
                access = MemberAccess::Private;
                break;
            default:
                break;
            }
            continue;
        }
        Restore<Optional<MemberAccess>> specified(context.specified_access,
                                                  access);
        /* (no member-declaration of an enclosing class is this member's) */
        Restore<SyntaxElement> declaring(context.declaring_member, {});
        /* [ext:gnu_extension_keyword]: it silences warnings of extensions */
        while (GnuExtensionDeclaration::accepts(e.kind()))
            e = syntax::extended(e);
        Optional<Declaration> before = context.scope().last();
        uint32_t refusals = context.refusals();
        uint32_t errors = context.errors();
        /* [temp.names]/7: a class template's member declaration keeps its
           constrained aliases' checks for each specialization */
        Restore<bool> saves(context.saves_checks,
                            context.scope().is_templated());
        ImpliedChecks checks(context, context.saved_checks);
        if (e.is(SyntaxKind::Unparsed)) {
            if (QualifiedNameRules(context).kept_names(e))
                context.not_yet(e, "class.mem",
                                "a member-declaration the parser kept as "
                                "tokens");
            context.lose_member(defined);
            continue;
        }
        DeprecatedUses uses(context);
        MemberDeclaration(e).visit(Overloaded{
            [&](MemberDeclaration d) {
                /* (the parser's error: the class is analysed without it) */
                if (context.after_syntax_errors && syntax::in_error(d))
                    return;
                context.not_yet(d, syntax_kind_subclause(d.kind()),
                                syntax_kind_name(d.kind()));
            },
            [&](MemberSimpleDeclaration d) {
                context.declaring_member = d;
                if (!TemplateDeclarationRules(rules, {.deferred = deferred})
                         .abbreviated_template(d)
                         .declared)
                    member_declaration(d);
            },
            [&](ClangFriendTypeDeclaration d) {
                FriendRules(rules, {.deferred = deferred}).friend_types(d);
            },
            /* [dcl.pre]/7: "An empty-declaration has no effect." */
            [&](EmptyDeclaration) {},
            [&](StaticAssertDeclaration d) {
                (void)StaticAssertRules(context).static_assert_declaration(d);
            },
            /* [class.mem]/3: a member alias-declaration declares a member
               typedef-name */
            [&](AliasDeclaration d) {
                (void)rules.alias_declaration(d, deferred);
            },
            /* [class.mem]/1: an opaque-enum-declaration is a
               member-declaration */
            [&](OpaqueEnumDeclaration d) {
                (void)EnumerationRules(rules).opaque_enum_declaration(d);
            },
            /* [enum.udecl]/3: its enumerators become members */
            [&](UsingEnumDeclaration d) {
                (void)EnumerationRules(rules).using_enum_declaration(
                    d, MemberAccessGiven{.access = access,
                                         .written = access_written});
            },
            /* [namespace.udecl] */
            [&](UsingDeclaration d) {
                (void)UsingRules(context).member_using_declaration(
                    d, MemberAccessGiven{.access = access,
                                         .written = access_written});
            },
            /* [temp.deduct.guide]/3: "for a member class template" */
            [&](DeductionGuide d) {
                ScratchFrame<TemplateParameter> none(context.scratch);
                TemplateDeclarationRules(rules, {.deferred = deferred})
                    .deduction_guide(d, none, {});
            },
            [&](FunctionDefinition d) {
                TemplateDeclarationRules::AbbreviatedTemplate template_ =
                    TemplateDeclarationRules(rules, {.deferred = deferred})
                        .abbreviated_template(d);
                if (template_.body)
                    bodies->append(*template_.body);
                if (!template_.declared)
                    member_function_definition(d, bodies);
            },
            /* [temp.expl.spec]/3: in the class that declares the template */
            [&](ExplicitSpecialization d) {
                Optional<MemberFunctionBody> body;

                (void)SpecializationRules(rules, {.deferred = deferred})
                    .explicit_specialization(d, body);
                if (body)
                    bodies->append(*body);
            },
            [&](syntax::TemplateDeclaration d) {
                /* [temp.mem]/2: "A local class of non-closure type shall not
                   have member templates." */
                if (defined.local_type()) {
                    context.ill_formed(d, "temp.mem",
                                       "templates cannot be declared inside of "
                                       "a local class");
                    return;
                }
                if (auto body =
                        TemplateDeclarationRules(rules, {.deferred = deferred})
                            .member_template(d))
                    bodies->append(*body);
            },
        });
        if (!checks.empty()) {
            Location at = context.location(e);
            context.keep_static_assert(
                at,
                {.condition = checks.requires_expression(at), .written = 0});
        }
        /* (an ill-formed one that declared nothing: its name is not reported
           again where it is used; an explicit specialization names what
           another declares) */
        bool failed = context.errors() != errors &&
                      context.scope().last() == before &&
                      !ExplicitSpecialization::accepts(e.kind());
        if (context.refusals() != refusals || failed) {
            Failure why = Failure::Diagnosed;
            if (context.refusals() != refusals)
                why = Failure::Unsupported;
            context.names_refused(e, {.why = why});
            context.member_failed(defined);
            if (MemberSimpleDeclaration::accepts(e.kind()) &&
                syntax::may_change_layout(MemberSimpleDeclaration(e)))
                context.member_refused(defined);
        }
        for (Declaration member : context.scope().members_after(before)) {
            context.member_accessed(member, access, access_written);
            if (auto object = member.as_data_member())
                if (auto c = object->anonymous_class())
                    AnonymousUnionRules(context).names_accessed(*c, access,
                                                                access_written);
            if (member.kind() == DeclarationKind::DataMember)
                context.data_member_accessed(defined, access);
        }
    }
}

/*
 * [class.mem]/1:
 *
 *     member-declaration:
 *         attribute-specifier-seq_opt decl-specifier-seq_opt member-declarator-list_opt ';'
 *         ...
 */
void MemberRules::member_declaration(syntax::MemberSimpleDeclaration written)
{
    if (!written.decl_specifier_seq()) {
        constructor_declaration(written);
        return;
    }
    /* (a declarator that is an identifier alone is a token of the
       declaration) */
    ScratchFrame<SyntaxElement> declarators(context.scratch);
    syntax::member_declarators(written, &declarators);
    DeclSpecifiers flags{.attributes = written.attribute_specifier_seq(),
                         .placeholder_allowed = true,
                         .class_template_allowed = true,
                         .thread_allowed = true,
                         .anonymous_allowed = true};
    auto type = rules.decl_specifier_seq(written.decl_specifier_seq(),
                                         !declarators.empty(), flags,
                                         {.deferred = deferred});
    if (!type) {
        Class of = *context.scope().owner()->as_class();
        context.lose_member(of);
        if (syntax::may_change_layout(written))
            context.member_refused(of);
        return;
    }
    if (flags.thread_ && (declarators.empty() || flags.friend_)) {
        context.not_yet(flags.thread_, "dcl.stc",
                        "thread_local where no variable is declared");
        return;
    }
    /* [class.mem]/13: "The optional attribute-specifier-seq in a
       member-declaration appertains to each of the entities declared by
       the member-declarators" (none: checked here) */
    if (declarators.empty() &&
        (!attributes(context, flags.attributes, AttributeSubject::Declared) ||
         !no_effects(context, flags.effects)))
        return;
    /* [dcl.spec.auto]: a friend function may have one, declared or
       defined */
    if (flags.placeholder &&
        (flags.typedef_ || (flags.friend_ && declarators.empty()))) {
        context.not_yet(flags.placeholder, "dcl.spec.auto",
                        "a placeholder type");
        return;
    }
    if (flags.friend_) {
        /* [ext:gnu_attributes]: GNU's before `friend`, the function's */
        if (!attributes(context, flags.attributes, AttributeSubject::Declared,
                        flags.effects))
            return;
        /* [temp.friend]/9 (clang's words) */
        if (SyntaxElement clause = syntax::member_requires_clause(written)) {
            /* [temp.constr.decl]/3 */
            if (!context.in_template()) {
                context.ill_formed(clause, "dcl.decl",
                                   "non-templated function cannot have a "
                                   "requires clause");
                return;
            }
            if (!declarators.empty())
                clause = declarators[0];
            context.ill_formed(clause, "temp.friend",
                               "non-template friend declaration with a "
                               "requires clause must be a definition");
            return;
        }
        FriendRules(rules, {.deferred = deferred})
            .friend_declaration(written, *type, flags, declarators);
        return;
    }
    if (flags.anonymous) {
        (void)AnonymousUnionRules(context).anonymous_object(*type, flags);
        return;
    }
    if (declarators.empty() && !rules.constexpr_nothing(flags, *type))
        return;
    /* [class.mem]/1: a member-declaration of a class and no declarator
       declares the class alone */
    if (declarators.empty() && (type->as_class() || type->is_enumeration()))
        return;
    if (declarators.empty()) {
        context.not_yet(written, "dcl.pre",
                        "a declaration without declarators");
        return;
    }
    for (SyntaxElement member : declarators) {
        if (SyntaxElement id = syntax::member_declarator_id(member))
            context.declarator_names(*type, context.name(id));
        member_declarator(member, syntax::member_requires_clause(written),
                          *type, flags);
    }
}

void MemberRules::member_bit_field(SyntaxElement member, SyntaxElement gnu,
                                   AttributeEffects own,
                                   const syntax::MemberDeclaratorParts &parts,
                                   Type type, const DeclSpecifiers &flags)
{
    if (!rules.not_member_function(flags) || !rules.not_constinit(flags) ||
        !rules.not_thread_local(flags) ||
        !member_storage(context, flags.storage, false))
        return;
    own.merge(flags.effects);
    if (!attributes(context, flags.attributes, AttributeSubject::DataMember,
                    own) ||
        !gnu_declarator(context, gnu, own) || !bit_field_effects(context, own))
        return;
    /* [ext:gnu_attributes] the bit-field's unit is aligned as the
       typedef-name of its type says */
    if (flags.alias.dependent) {
        context.not_yet(member, "ext:gnu_attributes",
                        "a bit-field of a dependent alignment");
        return;
    }
    own.symbol.alias_alignment = flags.alias.bytes;
    if (parts.declarator)
        redeclared_parameter(context, context.location(parts.declarator),
                             context.name(parts.declarator));
    (void)bit_field(parts, type, flags, own.symbol);
}

void MemberRules::member_function_declarator(const DeclaratorMeaning &meaning,
                                             const DeclSpecifiers &flags,
                                             const VirtualSpecifiers &virtuals)
{
    Type type = meaning.type;
    if (!rules.placeholder_of_virtual(flags, meaning))
        return;
    auto declared =
        member_function(meaning, type, flags.constexpr_,
                        flags.storage.kind == StorageClass::Static, virtuals);
    if (declared && !FunctionRules(rules).noreturn_declared(
                        meaning, flags.attributes, *declared, true))
        return;
    if (declared && flags.inline_)
        Function(*declared).mark_inline(context);
    if (declared)
        rules.declared_explicit(*declared, flags);
    if (declared)
        keep_member_declarator(context, *declared);
}

/* [class.static.data]/3: a static data member's declaration in its class is
   not a definition (unless inline or constexpr) */
void MemberRules::static_member_declarator(
    const DeclaratorMeaning &meaning,
    const syntax::MemberDeclaratorParts &parts, const DeclSpecifiers &flags)
{
    Type type = meaning.type;
    Class in = *context.scope().owner()->as_class();
    if (!LocalClassRules(context).static_data_member(
            context.location(meaning.id), rules.declared_name(meaning), in,
            class_key_spelling(in.key())))
        return;
    auto variable =
        VariableRules(rules, {.in_class = true})
            .variable_definition(meaning.id, type, flags, parts.initializer,
                                 meaning.effects.symbol);
    if (variable)
        (void)VariableRules(rules).variable_effects(*variable, meaning.effects);
}

void MemberRules::data_member_declarator(
    const DeclaratorMeaning &meaning,
    const syntax::MemberDeclaratorParts &parts, const DeclSpecifiers &flags)
{
    Type type = meaning.type;
    /* [dcl.constexpr]/1: a static data member may be constexpr, not a
       non-static one */
    if (flags.constexpr_.kind != ConstexprKind::None) {
        context.ill_formed(flags.constexpr_.at, "dcl.constexpr",
                           "a non-static data member declared constexpr");
        return;
    }
    if (flags.inline_) {
        context.ill_formed(flags.inline_, "dcl.inline",
                           "'inline' can only appear on functions and "
                           "non-local variables");
        return;
    }
    /* (a mode is in the type) */
    SymbolAttributes asked = meaning.effects.symbol;
    bool overlapping = asked.no_unique_address;
    asked.no_unique_address = false;
    SymbolAttributes others = asked.without_alignment();
    others.take_back(SymbolRequest::Unavailable);
    others.unavailable_message = none_value;
    if (!(others == SymbolAttributes()) &&
        !no_effects(context, meaning.effects))
        return;
    /* [dcl.spec.auto]/6: "A program that uses a placeholder type in a context not
       explicitly allowed in this subclause is ill-formed." */
    if (type.as_deduced_class()) {
        context.ill_formed(flags.placeholder, "dcl.type.class.deduct",
                           "use of class template '{}' requires template "
                           "arguments; argument deduction not allowed in "
                           "non-static class member",
                           type);
        return;
    }
    if (type.has_placeholder()) {
        context.ill_formed(flags.placeholder, "dcl.spec.auto",
                           "'auto' not allowed in non-static class member");
        if (auto whole = context.scope().owner()->as_class())
            Class(*whole).mark_lacking(context);
        return;
    }
    auto member_declared = data_member(
        meaning.id, type, flags.storage.kind == StorageClass::Mutable);
    if (member_declared && asked.asks_alignment()) {
        if (!strict_enough(context, context.location(meaning.effects.at), asked,
                           type))
            return;
        member_declared->add_symbol_attributes(context, asked);
    } else if (member_declared && asked.asks(SymbolRequest::Unavailable)) {
        member_declared->add_symbol_attributes(context, asked);
    } else if (member_declared) {
        member_declared->add_advice(context, asked.advice);
    }
    if (member_declared && overlapping)
        member_declared->mark_overlapping(context);
    /* (clang's thread-safety attributes: the locks are members too) */
    if (member_declared && meaning.effects.locks)
        deferred->await({.member = *member_declared,
                         .initializer = {},
                         .locks = meaning.effects.locks});
    /* [class.mem]/10: "A brace-or-equal-initializer shall appear only in
       the declaration of a data member" (it is its default member
       initializer), analysed once the class is complete */
    if (member_declared && parts.initializer) {
        context.await_member_initializer(*member_declared);
        deferred->await(
            {.member = *member_declared, .initializer = parts.initializer});
    }
}

/*
 * [class.mem]/1:
 *
 *     member-declarator:
 *         declarator virt-specifier-seq_opt pure-specifier_opt
 *         declarator requires-clause
 *         declarator brace-or-equal-initializer_opt
 *         identifier_opt attribute-specifier-seq_opt ':' constant-expression brace-or-equal-initializer_opt
 */
void MemberRules::member_declarator(SyntaxElement member,
                                    SyntaxElement requires_clause, Type type,
                                    const DeclSpecifiers &flags)
{
    SyntaxElement gnu = syntax::gnu_declarator(member);
    member = syntax::declarator_of_gnu(member);
    syntax::MemberDeclaratorParts parts{.declarator = member};
    VirtualSpecifiers virtuals{
        .virtual_ = flags.virtual_, .override_ = {}, .final_ = {}};
    if (!member.is_token() &&
        (!gnu || MemberDeclarator::accepts(member.kind())))
        MemberDeclarator(member).visit(Overloaded{
            [&](MemberDeclarator) {},
            [&](MemberDeclaratorWithParts with) {
                parts = syntax::member_declarator_parts(with);
                if (!requires_clause)
                    requires_clause = with.requires_clause();
                virtuals.pure = SyntaxElement(with.pure_specifier());
                VirtualFunctionRules(context).virt_specifiers(
                    parts.virt_specifiers, virtuals);
            },
        });
    if (parts.bit_field && flags.placeholder) {
        context.ill_formed(flags.placeholder, "dcl.spec.auto",
                           "'auto' not allowed in non-static struct member");
        return;
    }
    AttributeEffects own;
    /* [class.mem]/1: a bit-field's attribute-specifier-seq appertains to
       it */
    if (!attributes(context, parts.attributes, AttributeSubject::DataMember,
                    own) ||
        !attributes(context, parts.attributes_after_width,
                    AttributeSubject::DataMember, own) ||
        (!parts.bit_field && !no_effects(context, own)))
        return;
    /* [dcl.inline]/1: not on a bit-field or a non-static data member
       (neither is a variable: [basic.pre]/6) */
    if (flags.inline_ && parts.bit_field) {
        context.ill_formed(flags.inline_, "dcl.inline",
                           "'inline' can only appear on functions and "
                           "non-local variables");
        return;
    }
    if (parts.bit_field) {
        member_bit_field(member, gnu, own, parts, type, flags);
        return;
    }
    /* (a recovery point, as each member declarator below: its failure is
       reported, and the next member is analysed) */
    if (flags.typedef_ && !parts.initializer) {
        (void)rules.typedef_name(parts.declarator, type, flags, deferred);
        return;
    }
    auto meaning = rules.declarator(parts.declarator, type,
                                    {.of = rules.declarator_of_member(flags),
                                     .specifiers = flags.written,
                                     .deferred = deferred});
    if (!meaning)
        return;
    meaning = FunctionRules(rules).through_function_type(*meaning);
    if (!rules.return_placeholder(flags, *meaning) ||
        !member_storage(context, flags.storage, meaning->function))
        return;
    meaning = ConstraintRules(rules).constrained(requires_clause, *meaning);
    if (!meaning)
        return;
    meaning = entity_attributes(
        context, flags.attributes, flags.effects, gnu, *meaning,
        meaning->declared(true, flags.storage.kind == StorageClass::Static));
    if (!meaning)
        return;
    DeclaratorMeaning aligned = *meaning;
    if (!rules.take_alias(aligned, type, flags.alias,
                          flags.storage.kind == StorageClass::Static))
        return;
    meaning = aligned;
    if (!meaning->function && !rules.not_member_function(flags))
        return;
    if (!rules.constructor_specifiers(flags, *meaning))
        return;
    /* [class.mem]/1: a pure-specifier is a virtual function's
       ([class.abstract]/2), of clang's message for another member */
    if (virtuals.pure && !meaning->function) {
        context.ill_formed(meaning->id, "class.abstract",
                           "'{}' is not virtual and cannot be declared pure",
                           context.name(meaning->id));
        return;
    }
    /* [class.mem]/8: "an = immediately following the declarator is
       interpreted as introducing a pure-specifier if the declarator-id has
       function type": also one a typedef-name gives, which the parser does
       not know */
    SyntaxElement clause;
    if (parts.initializer)
        clause = syntax::equal_initializer_clause(parts.initializer);
    if (meaning->function && clause && clause.is_token() &&
        context.spells(clause, "0")) {
        virtuals.pure = parts.initializer;
        parts.initializer = {};
    }
    type = meaning->type;
    bool static_ = flags.storage.kind == StorageClass::Static;
    if (meaning->effects.property.at) {
        property_member(*meaning, type, flags, parts);
        return;
    }
    if (parts.initializer && (meaning->function || flags.typedef_)) {
        context.not_yet(parts.initializer, "dcl.fct.def",
                        "an initializer of a member function or typedef "
                        "declarator");
        return;
    }
    /* [dcl.constinit]/1: nor a non-static data member */
    if (!static_ || meaning->function)
        if (!rules.not_constinit(flags) || !rules.not_thread_local(flags))
            return;
    if (meaning->function)
        member_function_declarator(*meaning, flags, virtuals);
    else if (static_)
        static_member_declarator(*meaning, parts, flags);
    else
        data_member_declarator(*meaning, parts, flags);
}

/* [ext:microsoft_declspec]: a member declared __declspec(property):
   a name of its accessors, no member of the object */
void MemberRules::property_member(DeclaratorMeaning meaning, Type type,
                                  const DeclSpecifiers &flags,
                                  const syntax::MemberDeclaratorParts &parts)
{
    AttributeEffects::PropertyAccessors accessors =
        meaning.effects.take_property();
    Location at = context.location(meaning.id);
    if (meaning.function || flags.storage.kind != StorageClass::None ||
        flags.typedef_ || parts.initializer || type.has_placeholder()) {
        context.ill_formed(accessors.at, "ext:microsoft_declspec",
                           "'property' attribute only applies to non-static "
                           "data members");
        return;
    }
    if (!no_effects(context, meaning.effects))
        return;
    /* `T x[]`: x[i] is get(i) */
    type = type.element_type();
    Optional<Name> get, put;
    if (accessors.get)
        get = context.name(accessors.get);
    if (accessors.put)
        put = context.name(accessors.put);
    context.declare_property(at, rules.declared_name(meaning), type, get, put);
}

/* what the attributes of a bit-field ask of it: packed and aligned */
static Checked bit_field_effects(Context &context,
                                 const AttributeEffects &effects)
{
    const SymbolAttributes &asked = effects.symbol;
    if (asked.no_unique_address)
        return context.ill_formed(effects.at, "dcl.attr.nouniqueaddr",
                                  "'no_unique_address' attribute only applies "
                                  "to non-bit-field non-static data members");
    /* [dcl.align]/1: "An alignment-specifier may be applied to a variable or
       to a class data member, but it shall not be applied to a bit-field" */
    if (asked.alignas_)
        return context.ill_formed(effects.at, "dcl.align",
                                  "'alignas' attribute cannot be applied to a "
                                  "bit-field");
    if (asked.dependent_alignment || effects.mode || effects.vector.at ||
        !(asked.without_alignment() == SymbolAttributes()))
        return no_effects(context, effects);
    return done;
}

/* [class.bit]/1: the width's constant-expression, converted to a
   prvalue */
Analysed<Expression>
BitFieldRules::bit_field_width(const syntax::MemberDeclaratorParts &parts)
{
    ExpressionRules expressions(context);
    auto written_width = expressions.expression(parts.width);
    if (!written_width)
        return written_width.failure();
    if (Checked checked = expanded(context, *written_width,
                                   written_width->where(), "bit-field size");
        !checked)
        return checked.failure();
    /* (of a dependent type: the instantiation's to say) */
    if (!written_width->is_type_dependent() &&
        !written_width->type().is_integral() &&
        !written_width->type().is_enumeration())
        return context.ill_formed(parts.width, "class.bit",
                                  "integral constant expression must have "
                                  "integral or unscoped enumeration type");
    Expression prvalue = *written_width;
    if (!prvalue.is_prvalue())
        prvalue = new (context) LvalueToRvalue(prvalue);
    return prvalue;
}

/* its value, none when value-dependent; one past 64 bits is past every
   limit */
Analysed<Optional<int64_t>> BitFieldRules::width_value(Location at,
                                                       Expression prvalue)
{
    if (prvalue.is_value_dependent())
        return Optional<int64_t>();
    InitializationRules initialization(context);
    ConstantExpressionRules(context).constant_evaluated(prvalue);
    auto constant = initialization.constant_value(prvalue);
    if (!constant)
        return constant.failure();
    Optional<ConstantValue> value = *constant;
    /* [impl.clang]: one that folds is taken, with a warning */
    if (!value) {
        EvaluationResult folded =
            Evaluator(context, EvaluationPurpose::StaticData)
                .fold_integer(prvalue);
        if (folded.status != EvaluationStatus::Value)
            return context.ill_formed(at, "expr.const",
                                      "expression is not an integral constant "
                                      "expression");
        context.extension_warning(at, "gnu-folding-constant",
                                  "expression is not an integral constant "
                                  "expression; folding it to a constant is a "
                                  "GNU extension");
        initialization.explain_not_constant(prvalue, prvalue.type());
        value = folded.value;
    }
    common::Int128 requested =
        context.integer_of(*value, prvalue.type().representation());
    bool negative =
        context.is_signed(prvalue.type().representation()) && requested < 0;
    if (!negative && (requested < 0 || requested > INT64_MAX))
        return Optional<int64_t>(INT64_MAX);
    if (requested < INT64_MIN)
        return Optional<int64_t>(INT64_MIN);
    return Optional<int64_t>(static_cast<int64_t>(requested));
}

/* (its place in its class is counted in 32 bits) */
static constexpr int64_t widest_bit_field = int64_t{1} << 30;

/* [class.bit]/1, /3: of a bit-field of `type`, unnamed or not, the width
   `width` (none when it depends on a template parameter).  "A bit-field
   shall have integral or (possibly cv-qualified) enumeration type" */
Checked BitFieldRules::check_bit_field(Location at, Name name, Type type,
                                       Optional<int64_t> width)
{
    bool dependent = type.is_instantiation_dependent();
    if (!dependent && !type.is_integral() && !type.is_enumeration()) {
        if (name == Name(0))
            return context.ill_formed(at, "class.bit",
                                      "anonymous bit-field has non-integral "
                                      "type '{}'",
                                      type);
        return context.ill_formed(at, "class.bit",
                                  "bit-field '{}' has non-integral type '{}'",
                                  name, type);
    }
    if (!width)
        return done;
    if (*width < 0 && name == Name(0))
        return context.ill_formed(at, "class.bit",
                                  "anonymous bit-field has negative width ({})",
                                  *width);
    if (*width < 0)
        return context.ill_formed(at, "class.bit",
                                  "bit-field '{}' has negative width ({})",
                                  name, *width);
    if (*width == 0 && !(name == Name(0)))
        return context.ill_formed(at, "class.bit",
                                  "named bit-field '{}' has zero width", name);
    if (*width > widest_bit_field)
        return context.not_yet(at, "class.bit", "a bit-field this wide");
    if (dependent)
        return done;
    auto layout = context.layout(type);
    if (!layout)
        return context.not_yet(at, "class.bit", "a bit-field of this type");
    /* /1: "the extra bits are padding bits" */
    uint64_t bits = layout->size * 8;
    auto asked = static_cast<uint64_t>(*width);
    if (asked > bits && context.microsoft_layout()) {
        if (name == Name(0))
            return context.ill_formed(at, "class.bit",
                                      "width of anonymous bit-field ({} bits) "
                                      "exceeds the size of its type ({} bits)",
                                      *width, common::Int128{bits});
        return context.ill_formed(at, "class.bit",
                                  "width of bit-field '{}' ({} bits) exceeds "
                                  "the size of its type ({} bits)",
                                  name, *width, common::Int128{bits});
    }
    /* (a value's bits are counted in a byte: of a _BitInt alone more) */
    if (std::min(asked, bits) > UINT8_MAX)
        return context.not_yet(at, "class.bit",
                               "a bit-field of more than 255 bits of value");
    return done;
}

Checked
BitFieldRules::unnamed_bit_field(const syntax::MemberDeclaratorParts &parts,
                                 Type type, const DeclSpecifiers &flags,
                                 const SymbolAttributes &asked)
{
    if (flags.typedef_ || flags.storage.kind == StorageClass::Static ||
        flags.constexpr_.kind != ConstexprKind::None)
        return context.ill_formed(parts.width, "class.bit",
                                  "declaration does not declare anything");
    if (parts.initializer)
        return context.ill_formed(parts.width, "class.bit",
                                  "anonymous bit-field cannot have a "
                                  "default member initializer");
    /* [impl.clang] */
    if (type.is_const() || type.is_volatile())
        return context.ill_formed(parts.width, "class.bit",
                                  "anonymous bit-field cannot have "
                                  "qualifiers");
    auto expression = bit_field_width(parts);
    if (!expression)
        return expression.failure();
    auto width = width_value(context.location(parts.width), *expression);
    if (!width)
        return width.failure();
    if (Checked checked = check_bit_field(context.location(parts.width),
                                          Name(0), type, *width);
        !checked)
        return checked;
    Optional<ExpressionIndex> dependent;
    uint32_t known = 0;
    if (*width)
        known = static_cast<uint32_t>(**width);
    else
        dependent = expression->index();
    context.declare_unnamed_bit_field(*context.scope().owner()->as_class(),
                                      {.type = type,
                                       .alignment = asked.alignment,
                                       .width = known,
                                       .packed = asked.packed,
                                       .dependent_width = dependent});
    return done;
}

/*
 * [class.bit]/1:
 *
 *     identifier_opt attribute-specifier-seq_opt : constant-expression brace-or-equal-initializer_opt
 *
 * "The constant-expression shall be an integral constant expression with a
 * value greater than or equal to zero and is called the width of the
 * bit-field."  clang's messages
 */
Checked MemberRules::bit_field(const syntax::MemberDeclaratorParts &parts,
                               Type type, const DeclSpecifiers &flags,
                               const SymbolAttributes &asked)
{
    SyntaxElement id = parts.declarator;
    if (!context.lays_out_bit_fields())
        return context.not_yet(parts.width, "class.bit",
                               "a bit-field of Microsoft's layout");
    if (!id)
        return BitFieldRules(context).unnamed_bit_field(parts, type, flags,
                                                        asked);
    if (flags.typedef_)
        return context.ill_formed(id, "class.bit",
                                  "typedef member '{}' cannot be a bit-field",
                                  context.name(id));
    /* [class.static.data]/1: "A static data member is not part of the
       subobjects of a class" */
    if (flags.storage.kind == StorageClass::Static)
        return context.ill_formed(id, "class.bit",
                                  "static member '{}' cannot be a bit-field",
                                  context.name(id));
    if (flags.constexpr_.kind != ConstexprKind::None)
        return context.ill_formed(flags.constexpr_.at, "dcl.constexpr",
                                  "a non-static data member declared "
                                  "constexpr");
    if (!id.is_identifier())
        return context.not_yet(id, "class.bit",
                               "a bit-field of this declarator");
    auto expression = BitFieldRules(context).bit_field_width(parts);
    if (!expression)
        return expression.failure();
    auto width = BitFieldRules(context).width_value(
        context.location(parts.width), *expression);
    if (!width)
        return width.failure();
    if (Checked checked = BitFieldRules(context).check_bit_field(
            context.location(id), context.name(id), type, *width);
        !checked)
        return checked;
    auto declared =
        data_member(id, type, flags.storage.kind == StorageClass::Mutable);
    if (!declared)
        return declared.failure();
    SymbolAttributes of_field = asked;
    /* (a pattern's width that depends is a bit-field of some width) */
    uint32_t known = 1;
    if (*width)
        known = static_cast<uint32_t>(**width);
    else
        of_field.dependent_width = expression->index();
    context.make_bit_field(*declared, known);
    declared->add_symbol_attributes(context, of_field);
    /* [class.mem]/10: a bit-field may have a default member initializer */
    if (parts.initializer) {
        context.await_member_initializer(*declared);
        deferred->await(
            {.member = *declared, .initializer = parts.initializer});
    }
    return done;
}

/* [class.mfct]/1: "A member function may be defined in its class
   definition, in which case it is an inline member function" */
void MemberRules::member_function_definition(
    syntax::FunctionDefinition written,
    ScratchFrame<MemberFunctionBody> *bodies)
{
    /* [class.ctor]/1, /7: a constructor, of no decl-specifiers and no
       return type */
    DeclSpecifiers specifiers{.attributes = written.attribute_specifier_seq(),
                              .typeless = !written.decl_specifier_seq(),
                              .placeholder_allowed = true};
    Analysed<Type> return_type = Type::fundamental(FundamentalType::Void);
    uint32_t unknown = context.unnamed_types.unknown;
    if (written.decl_specifier_seq())
        return_type =
            rules.decl_specifier_seq(written.decl_specifier_seq(), true,
                                     specifiers, {.deferred = deferred});
    if (!return_type && context.unnamed_types.unknown != unknown)
        return_type = Type::fundamental(FundamentalType::Int);
    if (!return_type)
        return;
    auto meaning =
        rules.declarator(syntax::function_declarator(written), *return_type,
                         {.of = rules.declarator_of_member(specifiers),
                          .specifiers = specifiers.written,
                          .deferred = deferred});
    if (!meaning)
        return;
    /* [class.spaceship]/2: a defaulted <=> may return auto, deduced once
       the class is complete */
    bool deduced_order =
        written.function_body().defaulted() && meaning->function &&
        meaning->type.is_placeholder() &&
        rules.declared_name(*meaning) ==
            Name::operator_of(PreprocessingOpOrPunc::Spaceship);
    rules.carry_alias(meaning->type, specifiers.alias, true);
    if (!deduced_order && !rules.return_placeholder(specifiers, *meaning))
        return;
    meaning =
        ConstraintRules(rules).constrained(written.requires_clause(), *meaning);
    if (!meaning)
        return;
    /* [dcl.fct.def.general]/1: they appertain to the function */
    meaning = entity_attributes(context, written.attribute_specifier_seq(),
                                specifiers.effects, {}, *meaning,
                                AttributeSubject::Function);
    if (!meaning)
        return;
    if (!rules.names_typeless(specifiers.typeless, *meaning)) {
        (void)rules.no_constructor(*meaning);
        return;
    }
    if (specifiers.typedef_) {
        context.ill_formed(written.decl_specifier_seq(), "dcl.typedef",
                           "typedef in a function definition");
        return;
    }
    if (!meaning->function) {
        context.not_yet(syntax::function_declarator(written),
                        "dcl.fct.def.general",
                        "a function definition whose declarator declares "
                        "no function");
        return;
    }
    /* [class.friend]/6: "A function can be defined in a friend declaration
       of a class if and only if the class is a non-local class
       ([class.local]), the function name is unqualified, and the function
       has namespace scope"; /7: "Such a function is implicitly an inline
       ([dcl.inline]) function if it is attached to the global module", its
       body "in the (lexical) scope of the class in which it is defined"
       (analysed with the members') */
    if (specifiers.friend_) {
        if (context.scope().owner()->local_type()) {
            context.ill_formed(meaning->id, "class.friend",
                               "cannot define friend function in a local class "
                               "definition");
            return;
        }
        if (specifiers.storage.kind != StorageClass::None ||
            specifiers.virtual_) {
            context.not_yet(written, "class.friend",
                            "a friend function definition with a "
                            "storage-class-specifier or virtual");
            return;
        }
        auto befriended =
            FriendRules(rules, {.deferred = deferred})
                .friend_function(*meaning, *context.scope().owner()->as_class(),
                                 specifiers, true);
        if (!befriended)
            return;
        Function(*befriended)
            .add_symbol_attributes(context, meaning->effects.symbol);
        bool defined = befriended->is_defined();
        /* (the class's own bodies wait until it is complete; a template's
           are one definition each only where it is instantiated, as clang
           has it) */
        bool pattern = context.scope().owner()->as_class()->is_pattern();
        if (pattern && Declaration(*befriended).is_hidden())
            Function(*befriended).mark_befriended_pattern(context);
        for (MemberFunctionBody body : *bodies)
            defined = defined ||
                      (!pattern && body.function.name() == befriended->name() &&
                       body.function.scope() == befriended->scope() &&
                       body.function.parameters() == befriended->parameters() &&
                       !befriended->trailing_requires_clause());
        if (defined) {
            context.ill_formed(meaning->id, "basic.def.odr",
                               "redefinition of a function");
            return;
        }
        keep_function_declarator(context, *befriended, written);
        if (written.function_body().defaulted()) {
            /* [class.compare.default]/1: "shall be the first declaration of
               that function" (clang reports that once it is defined) */
            Location here = context.location(meaning->id);
            bool first = befriended->where() == here;
            if (!first) {
                Function(*befriended).mark_defaulted_later(context);
                context.comparisons_declared_before.append(
                    {.comparison = befriended->index(), .at = here});
            }
            (void)FunctionDefinitionRules(rules).defaulted_definition(
                written.function_body(), *befriended,
                *context.scope().owner()->as_class(), first);
            return;
        }
        if (!FunctionRules(rules).noreturn_declared(
                *meaning, written.attribute_specifier_seq(), *befriended, true))
            return;
        if (written.function_body().deleted()) {
            (void)FunctionDefinitionRules(rules).deleted_definition(
                written.function_body(), *befriended,
                befriended->where() != context.location(meaning->id));
            return;
        }
        Function(*befriended).mark_inline(context);
        bodies->append({.function = *befriended,
                        .parameters = meaning->parameters,
                        .body = written.function_body(),
                        .lexical = context.scope()});
        return;
    }
    if (!member_storage(context, specifiers.storage, true) ||
        !rules.not_constinit(specifiers) ||
        !rules.constructor_specifiers(specifiers, *meaning))
        return;
    VirtualSpecifiers virtuals{
        .virtual_ = specifiers.virtual_, .override_ = {}, .final_ = {}};
    virtuals.deleted_body = written.function_body().deleted();
    VirtualFunctionRules(context).virt_specifiers(
        syntax::function_virt_specifiers(written), virtuals);
    auto declared = member_function(
        *meaning, meaning->type, specifiers.constexpr_,
        specifiers.storage.kind == StorageClass::Static, virtuals);
    if (!declared ||
        !FunctionRules(rules).noreturn_declared(
            *meaning, written.attribute_specifier_seq(), *declared, true))
        return;
    Function(*declared).mark_inline(context);
    rules.declared_explicit(*declared, specifiers);
    /* [dcl.fct.def.delete]/1: a member deleted in its class (its first
       declaration: [class.mem]/5 declares a member once) has no body to
       analyse once the class is complete */
    syntax::FunctionBody body = written.function_body();
    keep_function_declarator(context, *declared, written);
    if (body.deleted()) {
        (void)FunctionDefinitionRules(rules).deleted_definition(body, *declared,
                                                                false);
        return;
    }
    if (body.defaulted()) {
        (void)FunctionDefinitionRules(rules).defaulted_definition(
            body, *declared, *context.scope().owner()->as_class());
        return;
    }
    bodies->append({.function = *declared,
                    .parameters = meaning->parameters,
                    .body = written.function_body()});
}

/* [dcl.stc]: a member's storage-class-specifier */
static Checked member_storage(Context &context, StorageClassSpecifier storage,
                              bool function)
{
    switch (storage.kind) {
    /* [class.static]/1: "A static member s of class X may be referred to
       using the qualified-id expression X::s" */
    case StorageClass::None:
    case StorageClass::Static:
        return done;
    /* [dcl.stc]/5: "The extern specifier shall not be used in the
       declaration of a class member" */
    case StorageClass::Extern:
        return context.ill_formed(storage.at, "dcl.stc", "an extern member");
    /* /8: "The mutable specifier shall appear only in the declaration of
       a non-static data member" (const and references are not analysed
       yet) */
    case StorageClass::Mutable:
        if (!function)
            return done;
        return context.ill_formed(storage.at, "dcl.stc",
                                  "a mutable member function");
    }
    return done;
}

/* [class.mfct]: a member function the member-specification declares */
Analysed<Function>
MemberRules::member_function(const DeclaratorMeaning &meaning, Type returns,
                             ConstexprSpecifier constexpr_, bool static_,
                             VirtualSpecifiers virtuals)
{
    SyntaxElement id = meaning.id;
    /* [class.free]/1, /5: "Any allocation function for a class T is a
       static member (even if not explicitly declared static)", and any
       deallocation function */
    static_ = static_ || context.name(id).is_allocation();
    if (!meaning.names_constructor &&
        TemplateDeclarationRules(rules, {.deferred = deferred})
            .names_class(id)) {
        context.drop_parameters(meaning.parameters);
        return context.ill_formed(id, "class.ctor",
                                  "constructor cannot have a return type");
    }
    if (Checked checked = rules.explicit_object_member(
            meaning, static_, static_cast<bool>(virtuals.virtual_));
        !checked) {
        context.drop_parameters(meaning.parameters);
        return checked.failure();
    }
    /* [dcl.fct.spec]/2: "The virtual specifier shall be used only in the
       initial declaration of a non-static class member function"; of a
       constructor, clang's "constructor cannot be declared 'virtual'" */
    if (virtuals.virtual_ && static_) {
        context.drop_parameters(meaning.parameters);
        return context.ill_formed(virtuals.virtual_, "dcl.fct.spec",
                                  "'virtual' can only appear on non-static "
                                  "member functions");
    }
    if (virtuals.virtual_ && meaning.names_constructor) {
        context.drop_parameters(meaning.parameters);
        return context.ill_formed(id, "class.ctor",
                                  "constructor cannot be declared "
                                  "'virtual'");
    }
    /* [class.static.mfct]/2: "A static member function shall not be
       virtual ... and it shall not be declared const, volatile, or const
       volatile" */
    if (static_ && meaning.parameters.of_object()) {
        SyntaxElement at = meaning.object_cv_written;
        if (!at)
            at = id;
        context.drop_parameters(meaning.parameters);
        return context.ill_formed(at, "class.static.mfct",
                                  "static member function cannot have '{}' "
                                  "qualifier",
                                  meaning.parameters.object_qualifiers());
    }
    Name name = rules.declared_name(meaning);
    /* [class.dtor]/1: "A prospective destructor shall take no
       arguments" */
    if (name.is_destructor() &&
        (meaning.parameters.count != 0 || meaning.parameters.variadic)) {
        context.drop_parameters(meaning.parameters);
        return context.ill_formed(id, "class.dtor",
                                  "destructor cannot have any parameters");
    }
    ParameterList parameters = context.parameter_list(meaning.parameters);
    if (name.is_allocation())
        if (Checked checked = AllocationRules(context).declaration(
                id, name, returns, parameters, static_);
            !checked) {
            context.drop_parameters(meaning.parameters);
            return checked.failure();
        }
    bool refused = false;
    if (name.is_operator() || name.is_literal_operator())
        if (Checked checked = OperatorFunctionRules(context).operator_function(
                context.location(id), name, parameters, true, static_);
            !checked) {
            if (checked.failure().why != Failure::Diagnosed) {
                context.drop_parameters(meaning.parameters);
                return checked.failure();
            }
            refused = true;
        }
    /* [class.mem]/5: "A member shall not be declared twice in the
       member-specification, except that a nested class or member class
       template can be declared and then later defined": a function of
       another parameter-type-list is an overload ([over.load]/1) */
    LookupResult here = context.declarations_here(name);
    for (auto it = here.begin(); it != here.end(); ++it) {
        Declaration previous = *it;
        auto function = previous.as_function();
        /* [class.conv.fct]/1: one of another type is another function */
        if (function && name.is_conversion() &&
            !(function->declared_return_type() == returns))
            continue;
        /* ([namespace.udecl]/14: a base's function is hidden, not declared
           twice) */
        if ((function && it.entry().is_using()) || previous.as_base_using())
            continue;
        if (function && !function->parameters().same_types(parameters))
            continue;
        if (function) {
            auto same =
                ConstraintRules(rules).same_constraint(*function, meaning);
            if (!same) {
                context.drop_parameters(meaning.parameters);
                return same.failure();
            }
            if (!*same)
                continue;
        }
        if (function && !(function->parameters() == parameters)) {
            if (Checked overloads =
                    overloads_by_object(id, *function, parameters, static_);
                !overloads) {
                context.drop_parameters(meaning.parameters);
                return overloads.failure();
            }
            continue;
        }
        /* [basic.scope.hiding]/2: its name hides a nested class's */
        if (previous.as_class() || previous.as_enumeration())
            continue;
        /* [over.load]/1: a function template of the name is overloaded */
        if (auto t = previous.as_template();
            t && t->templated() == DeclarationKind::Function)
            continue;
        context.drop_parameters(meaning.parameters);
        if (name.is_conversion())
            return context.ill_formed(id, "class.mem",
                                      "conversion function cannot be "
                                      "redeclared");
        return context.ill_formed(id, "class.mem", "a member declared twice");
    }
    Function declared = context.declare_function(context.location(id), name,
                                                 returns, meaning.parameters,
                                                 false, constexpr_.kind, false);
    LinkageRules(context).declared(declared);
    if (refused) {
        declared.mark_refused(context);
        if (Scope around = context.scope().outside_template_parameters();
            around.owner() && around.owner()->as_class())
            context.member_failed(*around.owner()->as_class());
    }
    if (meaning.conversion_return && returns.has_placeholder())
        declared.know_return_type(context, *meaning.conversion_return);
    if (deferred)
        deferred->declared(declared, meaning.parameters, context.scope());
    /* (reported: the member is declared all the same) */
    (void)defaults_to_the_end(context, parameters);
    if (static_)
        declared.mark_static_member(context);
    if (meaning.trailing_requires_clause)
        declared.constrain(context, *meaning.trailing_requires_clause);
    Class of = *context.scope().owner()->as_class();
    /* [dcl.constexpr]/1: "A destructor ... shall not be declared with the
       consteval specifier" (reported) */
    if (name.is_destructor() &&
        declared.constexpr_kind() == ConstexprKind::Consteval)
        context.ill_formed(id, "dcl.constexpr",
                           "destructor cannot be declared consteval");
    /* ... nor "an allocation function, or a deallocation function" */
    if (name.is_allocation() &&
        declared.constexpr_kind() == ConstexprKind::Consteval)
        context.ill_formed(id, "dcl.constexpr",
                           "'{}' cannot be declared consteval", name);
    if (ConversionFunctionId conversion = syntax::conversion_declarator_id(id);
        conversion && of.is_pattern()) {
        ScratchFrame<SyntaxElement> operators(context.scratch);
        syntax::conversion_type_parts(conversion, &operators);
        if (!operators.empty())
            context.conversion_operators.append(
                {.function = declared,
                 .where = context.location(operators.back())});
    }
    if (name.is_destructor())
        declared.mark_destructor_of(context, of);
    else if (meaning.names_constructor) {
        declared.mark_constructor_of(context, of);
        if (copy_member(declared, of))
            declared.mark_copying_constructor(context, of);
    }
    Checked overrides = done;
    if (static_)
        overrides =
            VirtualFunctionRules(context).static_overrides_none(declared, of);
    else if (!meaning.names_constructor)
        overrides =
            VirtualFunctionRules(context).declared(id, declared, of, virtuals);
    if (!overrides)
        return overrides.failure();
    return declared;
}

/* [over.load]/2.2, /2.3: member functions of one parameter-type-list are
   overloads by their implicit object parameters, unless one is static or
   one has a ref-qualifier and the other has none */
Checked MemberRules::overloads_by_object(SyntaxElement id, Function earlier,
                                         ParameterList parameters, bool static_)
{
    FunctionQualifiers here = parameters.object_qualifiers();
    FunctionQualifiers there = earlier.parameters().object_qualifiers();
    Checked result = done;
    if (static_ || earlier.is_static_member())
        result = context.ill_formed(id, "over.load",
                                    "static and non-static member functions "
                                    "with the same parameter types cannot be "
                                    "overloaded");
    else if (here.ref != RefQualifier::None && there.ref == RefQualifier::None)
        result = context.ill_formed(
            id, "over.load",
            "cannot overload a member function with ref-qualifier '{}' with a "
            "member function without a ref-qualifier",
            FunctionQualifiers{.ref = here.ref});
    else if (here.ref == RefQualifier::None && there.ref != RefQualifier::None)
        result = context.ill_formed(
            id, "over.load",
            "cannot overload a member function without a ref-qualifier with a "
            "member function with ref-qualifier '{}'",
            FunctionQualifiers{.ref = there.ref});
    if (!result)
        context.note(earlier.where(), "previous declaration is here");
    return result;
}

/* [class.ctor]/1: a member-declaration without decl-specifiers declares
   a constructor (each declarator one) */
void MemberRules::constructor_declaration(
    syntax::MemberSimpleDeclaration written)
{
    /* [class.mem]/13: they appertain to the constructors declared */
    AttributeEffects of_all;
    if (!attributes(context, written.attribute_specifier_seq(),
                    AttributeSubject::Function, of_all))
        return;
    ScratchFrame<SyntaxElement> declarators(context.scratch);
    if (MemberDeclaratorList list = written.member_declarator_list())
        list.visit(Overloaded{
            [&](MemberDeclaratorList one) { declarators.append(one); },
            [&](MemberDeclarators many) {
                syntax::list_items(many, &declarators);
            },
        });
    for (SyntaxElement member : declarators) {
        SyntaxElement requires_clause = syntax::member_requires_clause(written);
        /* (a destructor's virt-specifiers: ~C() override) */
        VirtualSpecifiers virtuals;
        AttributeEffects own;
        own.merge(of_all);
        SyntaxElement gnu = syntax::gnu_declarator(member);
        member = syntax::declarator_of_gnu(member);
        SyntaxElement written_declarator = member;
        if (!member.is_token() &&
            MemberDeclaratorWithParts::accepts(member.kind())) {
            MemberDeclaratorWithParts with(member);
            syntax::MemberDeclaratorParts parts =
                syntax::member_declarator_parts(with);
            if (with.pure_specifier() || parts.initializer || parts.bit_field) {
                context.not_yet(member, "class.ctor",
                                "a constructor's declarator with an "
                                "initializer");
                continue;
            }
            if (!attributes(context, with.attribute_specifier_seq(),
                            AttributeSubject::Function, own))
                continue;
            VirtualFunctionRules(context).virt_specifiers(parts.virt_specifiers,
                                                          virtuals);
            written_declarator = parts.declarator;
        }
        auto meaning = rules.declarator(
            written_declarator, Type::fundamental(FundamentalType::Void),
            {.of = DeclaratorOf::NonStaticMember, .deferred = deferred});
        if (!meaning)
            continue;
        if (!rules.names_typeless(true, *meaning)) {
            (void)rules.no_constructor(*meaning);
            continue;
        }
        meaning = ConstraintRules(rules).constrained(requires_clause, *meaning);
        if (!meaning)
            continue;
        meaning = entity_attributes(context, {}, own, gnu, *meaning,
                                    AttributeSubject::Function);
        if (!meaning)
            continue;
        auto declared =
            member_function(*meaning, meaning->type, {}, false, virtuals);
        if (declared)
            (void)FunctionRules(rules).noreturn_declared(*meaning, {},
                                                         *declared, true);
        if (declared)
            keep_member_declarator(context, *declared);
    }
}

/* [class.mem]/3: a member-declarator of an object type declares a
   non-static data member */
Analysed<DataMember> MemberRules::data_member(SyntaxElement id, Type type,
                                              bool mutable_)
{
    /* [class.mem]/15: "The type of a non-static data member shall not be
       an incomplete type" */
    /* a flexible array member, of unknown bound, has complete elements
       (GCC and clang take it, [ext:gnu_zero_length_array]; its place in the
       class: flexible_array_members) */
    Type object = type;
    if (type.is_array_of_unknown_bound())
        object = type.as_array()->element();
    /* (a dependent type is complete or not in each specialization) */
    if (Checked made =
            TemplateRules(context).complete(object, context.location(id));
        !made)
        return made.failure();
    /* (a member class's member of the class template around it, whose
       specialization is complete where the member class's is) */
    Type element = type.element_type();
    bool around = false;
    if (auto c = element.as_class())
        around = Declaration(*c).scope().is_template_parameters() &&
                 !(context.scope().owner() == Declaration(*c));
    /* (the current instantiation is dependent, and incomplete in every
       specialization: of the class being defined, not one around it,
       whose members' classes are defined with it complete) */
    bool own = element.as_class() &&
               context.scope().owner() == Declaration(*element.as_class());
    bool incomplete =
        !object.is_complete() &&
        (own || (!object.is_instantiation_dependent() && !around));
    auto of = context.scope().owner()->as_class();
    if (auto c = element.as_class();
        of && (incomplete || (c && c->lacks_subobject())))
        Class(*of).mark_lacking(context);
    if (incomplete)
        return context.ill_formed(id, "class.mem",
                                  "field has incomplete type '{}'", object);
    if (element.is_externref())
        return context.ill_formed(id, "class.mem",
                                  "field has sizeless type '{}'", object);
    if (element.qualifiers().space)
        return context.ill_formed(id, "ext:clang_address_space",
                                  "field may not be qualified with an address "
                                  "space");
    if (Checked checked = not_abstract(context, context.location(id), type,
                                       AbstractUse::DataMember);
        !checked)
        return checked.failure();
    /* [dcl.stc]/8: "The mutable specifier shall appear only in the declaration
       of a non-static data member ([class.mem]) whose type is neither
       const-qualified nor a reference type." (clang's words) */
    if (mutable_ && type.as_reference() && !context.microsoft_extensions())
        return context.ill_formed(id, "dcl.stc",
                                  "'mutable' cannot be applied to references");
    if (mutable_ && type.is_const())
        return context.ill_formed(id, "dcl.stc",
                                  "'mutable' and 'const' cannot be mixed");
    Name name = context.name(id);
    if (Checked checked = AnonymousUnionRules(context).no_reference_in_union(
            *context.scope().owner()->as_class(), context.location(id), name,
            type);
        !checked)
        return checked.failure();
    /* ([class.mem]/21 forbids the class's name only once it has a
       user-declared constructor: none is analysed yet) */
    /* [class.mem]/5: "A member shall not be declared twice in the
       member-specification" */
    if (auto earlier = context.scope().find(name);
        earlier && !earlier->as_class() && !earlier->as_enumeration() &&
        !NameLookup::placeholder_again(context, name, context.location(id),
                                       *earlier))
        return context.ill_formed(id, "class.mem", "a member declared twice");
    return context.declare_data_member(context.location(id), name, type,
                                       mutable_);
}

} // namespace cplusplus::sema2
