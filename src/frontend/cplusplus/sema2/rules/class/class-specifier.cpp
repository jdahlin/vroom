/*
 * class-specifier.cpp: [class.pre] class definitions, [class.mem] their
 * members, [dcl.type.elab] a class declared by an elaborated-type-specifier.
 *
 *     class-specifier:
 *         class-head '{' member-specification_opt '}'
 *     class-head:
 *         class-key attribute-specifier-seq_opt class-head-name class-virt-specifier_opt base-clause_opt
 *         class-key attribute-specifier-seq_opt base-clause_opt
 *
 * A class is no type of the model's yet: a declaration whose
 * decl-specifier-seq is a class-specifier or elaborated-type-specifier
 * alone, with no declarator, is analysed; a class named as the type of
 * something is refused.
 */
#include "../template/unexpanded-packs.h"
#include "../basic/linkage.h"
#include "class-completion.h"
#include "../template/implied-checks.h"
#include "../expression/source-location.h"
#include "abstract-classes.h"
#include "access.h"
#include "defaulted-comparison.h"
#include "local-class.h"
#include "../overload/enable-if.h"
#include "../declaration/declarations.h"
#include "../basic/allocation-functions.h"
#include "../template/templates.h"
#include "../../context/expression-nodes.h"
#include "../../context/specializations.h"
#include "../basic/name-lookup.h"
#include "../basic/qualified-lookup.h"
#include "../initialization/initialization.h"
#include "../expression/expressions.h"
#include "special-members.h"

namespace cplusplus::sema2
{

/* [class.pre]/1: class-key ::= class | struct | union */
Optional<ClassKey> class_key(SyntaxElement keyword)
{
    switch (keyword.keyword()) {
    case StandardKeyword::Class:
        return ClassKey::Class;
    case StandardKeyword::Struct:
        return ClassKey::Struct;
    case StandardKeyword::Union:
        return ClassKey::Union;
    default:
        return none_value;
    }
}

static Analysed<Type> base_class(Context &context,
                                 const syntax::BaseSpecifierParts &parts);
static Checked bit_field_effects(Context &context,
                                 const AttributeEffects &effects);
/* [class.pre]: the class a declaration of this name declares, new or
   redeclared */
static Analysed<Class> class_named(Context &context, SyntaxElement key_at,
                                   SyntaxElement id, ClassKey key,
                                   bool definition);
static Checked default_member_initializer(Context &context,
                                          const DeferredInitializer &deferred);
/* [dcl.stc]/5, /8: a member's (false: refused or ill-formed) */
static Checked member_storage(Context &context, StorageClassSpecifier storage,
                              bool function);

/* [class.pre]/2: in a class-head, "The optional attribute-specifier-seq
   appertains to the class", and so does GNU's after the class-specifier
   ([ext:gnu_attributes]): of what they ask, its alignment */
Checked DeclarationRules::class_attributes(syntax::ClassSpecifier written,
                                           AttributeEffects &effects,
                                           Optional<Template> pattern_of)
{
    uint8_t limit = context.alignment_limit(written);
    if (limit == SourceReader::other_layout_pragma)
        return context.not_yet(written, "cpp.pragma",
                               "a class in a region of a layout pragma other "
                               "than #pragma pack");
    effects.symbol.alignment_limit = limit;
    SyntaxElement name = written.class_head().identifier();
    if (!name)
        name = written.class_head().class_head_name();
    effects.symbol.nullable =
        context.nullable_class(written.class_head(), name);
    if (Checked checked =
            attributes(context, written.class_head().attribute_specifier_seq(),
                       AttributeSubject::Class, effects);
        !checked)
        return checked;
    if (pattern_of) {
        /* (a class template's declarations are the template's) */
        if (SyntaxElement id = written.class_head().identifier())
            if (Checked same = same_abi_tag(
                    context, *pattern_of, effects.symbol, context.location(id));
                !same)
                return same;
        if (Checked checked =
                template_attributes(written, *pattern_of, true, effects);
            !checked)
            return checked;
    }
    if (effects.signs_vtable_again)
        context.ill_formed(name, "ext:clang_ptrauth_vtable_pointer",
                           "multiple vtable pointer authentication policies "
                           "on '{}'",
                           context.name(name));
    SymbolAttributes rest =
        effects.symbol.without_alignment().without_visibility();
    rest.signs_vtable = none_value;
    rest.trivial_abi = false;
    rest.coroutine_return_type = false;
    rest.nullable = false;
    rest.abi_tag = none_value;
    rest.take_back(SymbolRequest::Excluded);
    rest.take_back(SymbolRequest::Unavailable);
    rest.unavailable_message = none_value;
    if (!(rest == SymbolAttributes()))
        return no_effects(context, effects);
    SyntaxElement among = class_among;
    class_among = {};
    if (!among)
        return done;
    AttributeEffects after;
    for (SyntaxElement specifier : syntax::decl_specifiers(SyntaxRef(among)))
        if (!specifier.is_token() &&
            specifier.is(SyntaxKind::GnuAttributeSpecifier) &&
            !syntax::is_declspec(specifier))
            if (Checked checked = attributes(context, specifier,
                                             AttributeSubject::Declared, after);
                !checked)
                return checked;
    /* (what else they ask is of the entities declared) */
    SymbolAttributes aligned;
    aligned.alignment = after.symbol.alignment;
    aligned.dependent_alignment = after.symbol.dependent_alignment;
    aligned.packed = after.symbol.packed;
    aligned.trivial_abi = after.symbol.trivial_abi;
    if (aligned.dependent_alignment && effects.symbol.dependent_alignment)
        return context.not_yet(written, "dcl.align",
                               "a second dependent alignment");
    effects.symbol.merge(aligned);
    return done;
}

/* [ext:clang_predefined_names]: the typedef-names preferred_name's
   arguments name, looked up where they are written (one that names no
   typedef-name is ignored, as an attribute that names nothing here) */
void DeclarationRules::preferred_names(Template of,
                                       const AttributeEffects &effects)
{
    for (uint32_t i = 0; i < effects.preferred_count; i++) {
        ScratchFrame<SyntaxElement> parts(context.scratch);
        bool global = false;
        if (!syntax::attribute_argument_name(effects.preferred[i], parts,
                                             global))
            continue;
        Optional<Declaration> found;
        uint32_t next = 0;
        if (!global) {
            auto first = NameLookup(context).unqualified(context.name(parts[0]),
                                                         parts[0]);
            if (!first)
                continue;
            found = first->first();
            next = 1;
        }
        for (; next < parts.size(); next++) {
            Optional<Scope> region;
            if (next == 0)
                region = context.global_scope();
            else if (auto space = found->as_namespace())
                region = space->members();
            else if (auto c = found->as_class())
                region = c->members();
            if (!region)
                break;
            found =
                context.lookup_in(*region, context.name(parts[next])).first();
            if (!found)
                break;
        }
        if (found && next == parts.size() && found->as_type_alias())
            context.add_preferred_name(of, *found);
    }
}

/* [ext:gnu_attributes]: what the attributes of a class template's
   declaration ask of the template, taken from `effects`; of one that is no
   definition its alignment too, which the definition's must be
   ([dcl.align]/6: "every defining declaration of that entity shall specify
   an equivalent alignment") */
Checked DeclarationRules::template_attributes(SyntaxElement at, Template of,
                                              bool definition,
                                              AttributeEffects &effects)
{
    preferred_names(of, effects);
    SymbolAttributes before = of.symbol_attributes();
    SymbolAttributes asked;
    asked.alignas_ = before.alignas_;
    asked.alignment = before.alignment;
    asked.dependent_alignment = before.dependent_alignment;
    if (definition && before.alignas_) {
        if (!effects.symbol.alignas_)
            return context.ill_formed(
                at, "dcl.align",
                "'alignas' must be specified on definition if it is "
                "specified on any declaration");
        Optional<Expression> first, second;
        if (auto e = before.dependent_alignment)
            first = context.expression(*e);
        if (auto e = effects.symbol.dependent_alignment)
            second = context.expression(*e);
        Equivalence same = TemplateRules(context).equivalent(first, second);
        if (same == Equivalence::Unknown)
            return context.not_yet(at, "dcl.align",
                                   "comparing these dependent alignments");
        if (same == Equivalence::Different ||
            before.alignment != effects.symbol.alignment)
            return context.ill_formed(at, "dcl.align",
                                      "redeclaration has different alignment "
                                      "requirement");
    }
    if (!definition && effects.symbol.alignas_ && !before.alignas_) {
        asked.alignas_ = true;
        asked.alignment = effects.symbol.alignment;
        asked.dependent_alignment = effects.symbol.dependent_alignment;
        effects.symbol.alignas_ = false;
        effects.symbol.alignment = 0;
        effects.symbol.dependent_alignment = none_value;
    }
    asked.no_specializations = effects.symbol.no_specializations;
    asked.no_specializations_message =
        effects.symbol.no_specializations_message;
    /* [ext:gnu_attributes]: what a declaration says of the members' symbols
       is the definition's too */
    if (definition)
        effects.symbol.inherit_symbols(before);
    else {
        asked.inherit_symbols(before);
        asked.inherit_symbols(effects.symbol);
        effects.symbol.drop_symbols();
        /* (of a definition made earlier: not given to it here) */
        if (of.pattern() && asked.has_symbols())
            return context.not_yet(at, "ext:gnu_attributes",
                                   "attributes of a class template declared "
                                   "after its definition");
    }
    /* ([impl.clang]: the last declaration's, not all of them) */
    if (!(asked == of.symbol_attributes()))
        context.set_symbol_attributes(of, asked);
    effects.symbol.no_specializations = false;
    effects.symbol.no_specializations_message = none_value;
    /* (no explicit instantiation names a class template with its class) */
    effects.symbol.take_back(SymbolRequest::Excluded);
    return done;
}

/* what ClassLayout does not place yet: a virtual table pointer of a packed
   class ([ext:gnu_attributes]), Microsoft's layout under #pragma pack */
Checked DeclarationRules::close_layout(Class defined)
{
    /* (each part's errors are its own) */
    Failures failed;
    SymbolAttributes of_class = defined.symbol_attributes();
    if (of_class.alignment_limit && defined.is_polymorphic() &&
        context.microsoft_layout())
        return context.not_yet(defined.where(), "cpp.pragma",
                               "a polymorphic class under #pragma pack");
    if (of_class.packed && defined.is_polymorphic())
        return context.not_yet(defined.where(), "ext:gnu_attributes",
                               "a packed polymorphic class");
    /* (laid out as the Itanium ABI says, whose bit-fields are others) */
    bool other_layout =
        context.microsoft_layout() && defined.has_virtual_bases();
    if (other_layout && defined.first_unnamed_bit_field())
        return context.not_yet(defined.where(), "class.bit",
                               "a bit-field of Microsoft's layout in a class "
                               "with virtual bases");
    for (Declaration d : defined.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        if (other_layout && member->bit_width()) {
            failed.add(context.not_yet(member->where(), "class.bit",
                                       "a bit-field of Microsoft's layout in "
                                       "a class with virtual bases"));
            continue;
        }
    }
    if (failed)
        return failed.failed();
    return flexible_array_members(defined);
}

/* [ext:gnu_zero_length_array] [impl.clang]: a member of an array of unknown
   bound, a flexible array member, ends its class (a union's members may all
   be), its elements' destruction runs no code, and the class it ends in has
   one too */
Checked DeclarationRules::flexible_array_members(Class defined)
{
    bool union_ = defined.key() == ClassKey::Union;
    Failures failed;
    Optional<DataMember> flexible;
    Optional<DataMember> last;
    bool ends = false;
    for (Declaration d : defined.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        if (flexible && !union_) {
            failed.add(context.ill_formed(
                flexible->where(), "ext:gnu_zero_length_array",
                "flexible array member '{}' with type '{}' is not at the end "
                "of struct",
                Declaration(*flexible), flexible->type()));
            flexible = none_value;
        }
        last = *member;
        Type type = member->type();
        if (type.is_array_of_unknown_bound()) {
            flexible = *member;
            ends = true;
            if (type.is_destroyed_nontrivially())
                failed.add(context.ill_formed(
                    member->where(), "ext:gnu_zero_length_array",
                    "flexible array member '{}' of type '{}' with non-trivial "
                    "destruction",
                    Declaration(*member), type));
            continue;
        }
        if (auto c = type.as_class();
            union_ && c && c->has_flexible_array_member())
            ends = true;
    }
    if (!union_ && last)
        if (auto c = last->type().as_class();
            c && c->has_flexible_array_member())
            ends = true;
    if (ends)
        context.make_flexible_array(defined);
    if (failed)
        return failed.failed();
    return done;
}

Analysed<Class>
DeclarationRules::class_specifier(syntax::ClassSpecifier written,
                                  Optional<Template> pattern_of)
{
    syntax::ClassHead head = written.class_head();
    AttributeEffects effects;
    if (Checked checked = class_attributes(written, effects, pattern_of);
        !checked)
        return checked.failure();
    auto key = class_key(syntax::class_key(head));
    if (!key) {
        return context.not_yet(head, "class.pre", "this class-head");
    }
    if (head.class_head_name() && !pattern_of)
        return member_class_definition(written, *key, effects);
    /* [class.pre]/1: "A class-specifier whose class-head omits the
       class-head-name defines an unnamed class"; a typedef may name it for
       linkage ([dcl.typedef]/9) */
    if (!head.identifier() && !head.class_head_name()) {
        Class unnamed =
            context.declare_class(context.location(head), Name(0), *key);
        unnamed.add_symbol_attributes(context, effects.symbol);
        unnamed.add_pragma_visibility(context, context.location(head));
        return class_body(written, unnamed);
    }
    /* (beside a class-head-name, the identifier is the
       class-virt-specifier) */
    SyntaxElement id;
    if (!head.class_head_name())
        id = head.identifier();
    /* ([temp.mem]: a member class template's definition outside its class,
       in its parameters' region) */
    if (!id)
        id = syntax::qualified_class_head_name(
                 ClassHeadName(head.class_head_name()))
                 .class_name;
    /* [temp.expl.spec]/16: a member class template's own definition, for
       one specialization of the class template */
    if (pattern_of && respecializes(*pattern_of)) {
        Class made = context.declare_hidden_class(
            pattern_of->scope(), context.location(id), context.name(id), *key);
        context.enclose_members(made, context.scope());
        pattern_of->set_pattern(context, made);
        made.add_symbol_attributes(context, effects.symbol);
        made.add_pragma_visibility(context, context.location(id));
        return class_body(written, made);
    }
    auto defined =
        class_named(context, syntax::class_key(head), id, *key, true);
    if (!defined)
        return defined.failure();
    if (!pattern_of && defined->symbol_attributes().alignas_)
        if (Checked same = same_alignment(written, *defined, effects); !same)
            return same.failure();
    /* [temp.dep.type]/1: its members name the current instantiation */
    if (pattern_of)
        pattern_of->set_pattern(context, *defined);
    if (Checked same = same_abi_tag(context, *defined, effects.symbol,
                                    context.location(id));
        !same)
        return same.failure();
    defined->add_symbol_attributes(context, effects.symbol);
    defined->add_pragma_visibility(context, context.location(id));
    return class_body(written, *defined);
}

/* [dcl.align]/6: "every defining declaration of that entity shall specify
   an equivalent alignment" as an earlier declaration's */
Checked DeclarationRules::same_alignment(SyntaxElement at, Class of,
                                         const AttributeEffects &effects)
{
    SymbolAttributes before = of.symbol_attributes();
    if (!effects.symbol.alignas_)
        return context.ill_formed(at, "dcl.align",
                                  "'alignas' must be specified on definition "
                                  "if it is specified on any declaration");
    if (before.dependent_alignment || effects.symbol.dependent_alignment)
        return context.not_yet(at, "dcl.align",
                               "comparing these dependent alignments");
    if (before.alignas_ && before.alignment != effects.symbol.alignment)
        return context.ill_formed(at, "dcl.align",
                                  "redeclaration has different alignment "
                                  "requirement");
    return done;
}

/* whether what a lookup of `name` in `region` found is the region's own
   member, or a using-declaration's */
static bool declares_itself(Context &context, const QualifiedRegion &region,
                            Name name, const LookupResult &found)
{
    if (region.kind() == QualifiedRegion::Kind::Class)
        return !found.scope() || *found.scope() == region.members();
    if (found.empty() || found.first_entry()->is_using())
        return true;
    ScratchFrame<Scope> declaring(context.scratch);
    NameLookup(context).declaring(region.members(), name, declaring);
    return !declaring.empty();
}

/* [class.nest]/3: "If class X is defined in a namespace scope, a nested
   class Y may be declared in class X and later defined in the definition of
   class X or be later defined in a namespace scope enclosing the definition
   of class X" (and [class.local]/[dcl.meaning] so of a namespace's) */
Analysed<Class>
DeclarationRules::member_class_definition(syntax::ClassSpecifier written,
                                          ClassKey key,
                                          const AttributeEffects &effects)
{
    syntax::QualifiedClassHeadName qualified =
        syntax::qualified_class_head_name(
            ClassHeadName(written.class_head().class_head_name()));
    SyntaxElement id = qualified.class_name;
    SyntaxElement head = written.class_head().class_head_name();
    /* (`template class X<int> {}`: clang's words) */
    if (instantiating && (SimpleTemplateId::accepts(head.kind()) ||
                          (id && syntax::is_template_id(id))))
        return context.ill_formed(id, "temp.expl.spec",
                                  "explicit template instantiation cannot "
                                  "have a definition; if this definition is "
                                  "meant to be an explicit specialization, "
                                  "add '<>' after the 'template' keyword");
    if (!id || !id.is_identifier())
        return context.not_yet(written.class_head(), "class.pre",
                               "this class-head-name");
    Name name = context.name(id);
    Optional<Class> declared;
    {
        /* [class.access]/6: the names of the nested-name-specifier are used
           as from the member declared */
        DeferredAccessCheck access(context);
        auto region =
            nested_name_specifier(context, qualified.nested_name_specifier);
        if (!region)
            return region.failure();
        if (region->kind() == QualifiedRegion::Kind::Enumeration)
            return not_found_in(context, id, *region, class_key_spelling(key));
        auto found = QualifiedNameRules(context).lookup(*region, name, id);
        if (!found)
            return found.failure();
        access.collected();
        if (auto first = found->first())
            declared = first->as_class();
        /* [class.friend]/11: one that a friend declaration declared is found
           by no lookup, but it is a member of its namespace */
        if (!declared && region->kind() != QualifiedRegion::Kind::Class)
            declared = region->members().hidden_class(name);
        /* [class.nest]/3, [namespace.memdef]/2: a member of the class or
           namespace itself, not of a base class or a nominated namespace */
        if (declared && !declares_itself(context, *region, name, *found))
            return not_found_in(context, id, *region, class_key_spelling(key));
        if (declared && specialization_heads == 0 && !heads)
            if (Checked counted =
                    template_headers(declared->scope(), false, id);
                !counted)
                return counted.failure();
        if (declared)
            context.used_by.region = declared->scope();
    }
    if (!declared)
        return context.ill_formed(
            id, "class.pre", "no class named '{}' is declared there", name);
    /* [class.nest]/3: "in a namespace scope enclosing the definition" */
    bool encloses = context.scope().kind() != ScopeKind::Namespace;
    for (Optional<Scope> s = declared->scope(); s; s = s->enclosing())
        encloses = encloses || *s == context.scope();
    Scope outer = declared->scope();
    while (outer.kind() != ScopeKind::Namespace)
        outer = *outer.enclosing();
    if (declared->scope().kind() == ScopeKind::Class &&
        context.scope() == declared->scope())
        return context.ill_formed(id, "class.nest",
                                  "extra qualification on member '{}'", name);
    qualified_in_own_namespace(id, declared->scope());
    if (!encloses && outer.owner())
        return context.ill_formed(
            id, "class.nest",
            "cannot define or redeclare '{}' here because namespace '{}' does "
            "not enclose namespace '{}'",
            name, *context.scope().owner(), *outer.owner());
    /* [class.nest]/3: a namespace's only "in a namespace scope enclosing the
       definition of class X"; [class.local]/3: a local class's "in the same
       scope as the definition of class X" (clang's words) */
    if (context.scope().is_block()) {
        auto local = declared->local_type();
        if (!local)
            return context.ill_formed(id, "class.nest",
                                      "definition or redeclaration of '{}' not "
                                      "allowed inside a function",
                                      name);
        if (!(local->scope() == context.scope()))
            return context.ill_formed(id, "class.local",
                                      "nested local class '{}' must be defined "
                                      "in the same block scope as '{}'",
                                      name, local->name());
    }
    if (declared->is_defined()) {
        Failed failed = context.ill_formed(id, "basic.def.odr",
                                           "redefinition of '{}'", name);
        context.note(declared->where(), "previous definition is here");
        return failed;
    }
    if ((key == ClassKey::Union) != (declared->key() == ClassKey::Union))
        return context.ill_formed(id, "dcl.type.elab",
                                  "a class-key that does not agree with the "
                                  "class's declaration");
    if (declared->scope().kind() == ScopeKind::Class)
        member_not_exported(context, id);
    else if (Checked again = redeclared_in_module(context, id, *declared);
             !again)
        return again.failure();
    /* [basic.scope.class]/1: its definition is in the region that declares
       it */
    Scope around = declared->scope();
    /* [temp.mem.class]/1: the names of its template-heads are its class
       template's parameters' */
    if (heads) {
        around = head_scope(around);
        context.enclose_members(*declared, around);
    }
    EnteredScope in(context, around);
    declared->add_symbol_attributes(context, effects.symbol);
    declared->add_pragma_visibility(context, context.location(id));
    return class_body(written, *declared);
}

/* (a recovery point: a body that fails is reported, and the next is
   analysed; the class stays defined) */
void DeclarationRules::member_body(const MemberFunctionBody &deferred,
                                   Scope around)
{
    if (!parameters_complete(deferred.function))
        return;
    /* [temp.local]/6: a member template's pattern in its parameters'
       region */
    if (deferred.function.scope().is_template_parameters())
        around = deferred.function.scope();
    if (deferred.lexical)
        around = *deferred.lexical;
    EnteredScope in(context, around);
    (void)function_body(deferred.body, deferred.function.return_type(),
                        deferred.parameters, deferred.function);
}

/* (once the outermost class's exception specifications are known, of its
   nested classes too; each a recovery point) */
void DeclarationRules::overriders_no_laxer(Class of)
{
    for (Declaration member : of.members())
        if (auto inner = member.as_class();
            inner && inner->is_defined() && inner->scope() == of.members())
            overriders_no_laxer(*inner);
    (void)exceptions_no_laxer(context, of);
}

/* [dcl.fct.def.default]: of the class and its member classes, whose default
   member initializers are known by now; each a recovery point */
static void constexpr_defaulted(Context &context, Class of)
{
    for (Declaration member : of.members())
        if (auto inner = member.as_class();
            inner && inner->is_defined() && inner->scope() == of.members())
            constexpr_defaulted(context, *inner);
    SpecialMemberRules(context).constexpr_defaulted(of);
}

/* [class.mem]: the class-specifier's base-clause and members, of the class
   `defined` it declares */
Analysed<Class> DeclarationRules::class_body(syntax::ClassSpecifier written,
                                             Class defined)
{
    Restore<Optional<const TemplateHeads &>> outside(heads, none_value);
    /* (a member template of a class that is a specialization is none) */
    Restore<bool> members(specializing_member_template, false);
    if (auto key = class_key(syntax::class_key(written.class_head())))
        context.defined_with_key(defined, *key);
    /* (of a class's member, not a namespace's or a block's) */
    bool anonymous = anonymous_body && context.scope().owner() &&
                     context.scope().owner()->as_class();
    Restore<bool> nested_specifiers(anonymous_body, false);
    ImmediateAccess immediate(context);
    syntax::ClassHead head = written.class_head();
    /* [class.pre]/5: "If a class is marked with the class-virt-specifier
       final and it appears as a class-or-decltype in a base-clause, the
       program is ill-formed" (the base-clause's check) */
    if (SyntaxElement virt = syntax::class_virt_specifier(head);
        virt && context.spells(virt, "final"))
        context.make_final(defined);
    /* [class.derived]/2: the base-clause is analysed before the class's
       members, its names looked up in the scope around the class */
    if (BaseClause clause = head.base_clause())
        /* (a base in error is none, and the class is defined without it; a
           local class's fails the function's instantiation, noted) */
        if (Checked checked = base_clause(defined, clause);
            !checked &&
            (checked.failure().why != Failure::Diagnosed ||
             context.is_trapping() || context.enclosing_function())) {
            context.definition_refused(defined);
            return checked.failure();
        }
    EnteredScope body(context, defined.members());
    ScratchFrame<MemberFunctionBody> bodies(context.scratch);
    OwnedArray<DeferredInitializer> initializers;
    OwnedArray<DeferredDefault> defaults;
    OwnedArray<DeferredException> exceptions;
    OwnedArray<Context::DeferredDiagnosis> diagnoses;
    OwnedArray<MemberFunctionBody> nested_bodies;
    /* [class.mem]/6: the default arguments and bodies of a nested class
       are complete-class contexts of the enclosing class too: they wait for
       the outermost class */
    bool nested = static_cast<bool>(deferred_bodies);
    {
        Optional<OwnedArray<DeferredDefault> &> outer_defaults = defaults;
        Optional<OwnedArray<MemberFunctionBody> &> outer_bodies = nested_bodies;
        Optional<OwnedArray<DeferredException> &> outer_exceptions = exceptions;
        Optional<OwnedArray<Context::DeferredDiagnosis> &> outer_diagnoses =
            diagnoses;
        if (nested) {
            outer_diagnoses = context.pending_diagnoses;
            outer_exceptions = pending_exceptions;
            outer_defaults = deferred_defaults;
            outer_bodies = deferred_bodies;
        }
        Restore<Optional<OwnedArray<DeferredDefault> &>> pending(
            deferred_defaults, *outer_defaults);
        Restore<Optional<OwnedArray<DeferredException> &>> specified(
            pending_exceptions, *outer_exceptions);
        Restore<Optional<OwnedArray<Context::DeferredDiagnosis> &>> diagnosed(
            context.pending_diagnoses, outer_diagnoses);
        Restore<Optional<OwnedArray<MemberFunctionBody> &>> later(
            deferred_bodies, *outer_bodies);
        Restore<Optional<OwnedArray<DeferredInitializer> &>> deferred(
            deferred_initializers, initializers);
        if (written.member_specification())
            member_specification(written.member_specification(), &bodies);
    }
    if (Checked equality =
            ComparisonRules(context, defined).declare_equality(defined);
        !equality)
        return equality.failure();
    if (Checked laid_out = close_layout(defined); !laid_out)
        return laid_out.failure();
    /* [class.mem]/7: "A class is considered a completely-defined object
       type (or complete type) at the closing } of the class-specifier." */
    members_named_as_class(context, defined);
    SpecialMemberRules(context).inherit_constructors(defined);
    ClassCompletion(context).complete(defined);
    AllocationRules(context).completed_class_deallocation(defined);
    completed_overriders(context, defined);
    /* (a static data member of the class itself, declared before the class
       was complete; a recovery point) */
    for (Declaration d : defined.members())
        if (auto member = d.as_variable())
            if (abstract_class(member->type()) == Optional<Class>(defined))
                (void)not_abstract(context, member->where(), member->type(),
                                   AbstractUse::Variable);
    /* [dcl.align]/5 (its layout has the stricter of the two) */
    if (Checked aligned =
            strict_enough(context, defined.where(), defined.symbol_attributes(),
                          Type::of_class(defined));
        !aligned)
        return aligned.failure();
    /* [class.mem]/6: a default member initializer is a complete-class
       context, too (each a recovery point) */
    /* [class.union.anon]/4: at most one of a union's variant members has a
       default member initializer (clang's words) */
    if (Checked one = one_variant_initializer(defined, initializers); !one)
        return one.failure();
    /* [class.mem]/6: a default member initializer is a complete-class context
       of the enclosing class too */
    if ((anonymous || nested) && deferred_initializers) {
        for (DeferredInitializer deferred : initializers)
            deferred_initializers->append(deferred);
        initializers.clear();
    }
    /* (before the initializers and bodies, whose calls use them) */
    if (!nested) {
        deferred_default_arguments(defaults);
        deferred_exceptions(exceptions);
        EnableIfRules(context).deferred_diagnoses(diagnoses);
        overriders_no_laxer(defined);
    }
    for (DeferredInitializer deferred : initializers)
        (void)default_member_initializer(context, deferred);
    if (!nested)
        constexpr_defaulted(context, defined);
    if (Checked compared = ComparisonRules(context, defined).define(defined);
        !compared)
        return compared.failure();
    if (nested) {
        for (MemberFunctionBody deferred : bodies)
            deferred_bodies->append(deferred);
        return defined;
    }
    /* [class.mem]/6: a function body is a complete-class context: analysed
       once the class is complete */
    for (MemberFunctionBody deferred : nested_bodies)
        member_body(deferred, deferred.function.scope());
    for (MemberFunctionBody deferred : bodies)
        member_body(deferred, context.scope());
    return defined;
}

/* [class.mem]/20: "every static data member of class T" shall have a name
   different from T; /21: "In addition, if class T has a user-declared
   constructor, every non-static data member of class T shall have a name
   different from T." (clang's words, each a recovery point) */
void DeclarationRules::members_named_as_class(Context &context, Class defined)
{
    Name name = Declaration(defined).name();
    if (name == Name(0))
        return;
    bool constructor = false;
    for (Declaration member : defined.members())
        constructor =
            constructor ||
            (member.name().is_constructor() &&
             !(member.as_function() && member.as_function()->is_implicit()));
    for (Declaration member : defined.members())
        if (member.name() == name &&
            (member.as_variable() || (constructor && member.as_data_member())))
            context.ill_formed(member.where(), "class.mem",
                               "member '{}' has the same name as its class",
                               name);
}

const char *class_key_spelling(ClassKey key)
{
    switch (key) {
    case ClassKey::Class:
        return "class";
    case ClassKey::Struct:
        return "struct";
    case ClassKey::Union:
        return "union";
    }
    return "class";
}

/*
 *     elaborated-type-specifier:
 *         class-key attribute-specifier-seq_opt nested-name-specifier_opt identifier
 *         ...
 *
 * [class.name]/2: "A class declaration introduces the class name into the
 * scope where it is declared"; the class-key alone and an identifier
 */
Analysed<Type>
DeclarationRules::elaborated_class(syntax::ElaboratedClassSpecifier written,
                                   bool declaration_alone)
{
    auto key = class_key(syntax::class_key(written));
    /* [temp.explicit]/4: "If the explicit instantiation is for a class or
       member class, the elaborated-type-specifier in the declaration
       shall include a simple-template-id" */
    if (key && instantiating && written.simple_template_id() &&
        !written.nested_name_specifier()) {
        AttributeEffects effects;
        if (Checked checked =
                attributes(context, written.attribute_specifier_seq(),
                           AttributeSubject::Class, effects);
            !checked)
            return checked.failure();
        if (!(effects.symbol.without_visibility() == SymbolAttributes()))
            if (Checked checked = no_effects(context, effects); !checked)
                return checked.failure();
        auto type = template_id_type(written.simple_template_id());
        if (type && !type->as_class())
            return context.not_yet(written, "temp.explicit",
                                   "an explicit instantiation of this type");
        if (type && !(effects.symbol == SymbolAttributes()))
            type->as_class()->add_symbol_attributes(context, effects.symbol);
        return type;
    }
    if (!key || (written.attribute_specifier_seq() && !declaration_alone))
        return context.not_yet(written, "dcl.type.elab",
                               "this elaborated-type-specifier");
    /* [dcl.type.elab]/1: of `class-key attribute-specifier-seq identifier
       ;` alone, they appertain to the class */
    AttributeEffects effects;
    if (Checked checked = attributes(context, written.attribute_specifier_seq(),
                                     AttributeSubject::Class, effects);
        !checked)
        return checked.failure();
    effects.symbol.nullable =
        context.nullable_class(written, written.identifier());
    /* (trivial_abi or _Nullable on a declaration alone is the class's,
       however it is later defined) */
    SymbolAttributes others =
        effects.symbol.without_visibility().without_alignment();
    others.trivial_abi = false;
    others.nullable = false;
    others.signs_vtable = none_value;
    if (!(others == SymbolAttributes()))
        if (Checked checked = no_effects(context, effects); !checked)
            return checked.failure();
    /* [dcl.type.elab]/1: "If an elaborated-type-specifier is the sole
       constituent of a declaration, the declaration is ill-formed unless it
       is an explicit specialization, an explicit instantiation or it has
       one of the following forms: class-key attribute-specifier-seq_opt
       identifier ;" (clang's words) */
    if (declaration_alone && written.nested_name_specifier() && !instantiating)
        return context.ill_formed(written, "dcl.type.elab",
                                  "forward declaration of {} cannot have a "
                                  "nested name specifier",
                                  class_key_spelling(*key));
    /* [dcl.type.elab]/2: "class-key attribute-specifier-seq_opt identifier
       ;" alone declares the class in the current scope; otherwise the
       identifier is looked up first ([basic.lookup.elab]) and names the
       class found, or declares one ([basic.scope.pdecl]/7) */
    if (declaration_alone && written.identifier() &&
        !written.nested_name_specifier()) {
        auto declared = class_named(context, syntax::class_key(written),
                                    written.identifier(), *key, false);
        if (!declared)
            return declared.failure();
        if (declared->is_defined() && effects.symbol.alignas_)
            if (Checked same = same_alignment(written, *declared, effects);
                !same)
                return same.failure();
        if (Checked same = same_abi_tag(context, *declared, effects.symbol,
                                        context.location(written.identifier()));
            !same)
            return same.failure();
        if (!(effects.symbol == SymbolAttributes()))
            declared->add_symbol_attributes(context, effects.symbol);
        if (!declared->is_defined())
            declared->add_pragma_visibility(
                context, context.location(written.identifier()));
        return Type::of_class(*declared);
    }
    auto found = elaborated_class_found(written, *key);
    if (!found)
        return found.failure();
    if (*found) {
        /* ([ext:gnu_attributes]: an explicit instantiation's) */
        auto named = (*found)->as_class();
        if (instantiating && named && !(effects.symbol == SymbolAttributes()))
            named->add_symbol_attributes(context, effects.symbol);
        return **found;
    }
    /* [basic.scope.pdecl]/7.2: "the identifier is declared in the smallest
       namespace or block scope that contains the declaration" */
    EnteredScope entered(context, context.scope().namespace_or_block());
    auto declared = class_named(context, syntax::class_key(written),
                                written.identifier(), *key, false);
    if (!declared)
        return declared.failure();
    return Type::of_class(*declared);
}

/* [basic.lookup.elab]: the class an elaborated-type-specifier names, "ignoring
   any non-type names"; none: an unqualified identifier that names nothing
   declared, or a name [namespace.memdef]/3's friend declarations do not
   consider (the caller declares it) */
Analysed<Optional<Type>> DeclarationRules::elaborated_class_found(
    syntax::ElaboratedClassSpecifier written, ClassKey key)
{
    Optional<Type> named;
    SyntaxElement id = written.identifier();
    if (SimpleTemplateId template_id = written.simple_template_id()) {
        id = template_id;
        Analysed<Type> type(Type::fundamental(FundamentalType::Void));
        if (written.nested_name_specifier())
            type = type_named_in(written.nested_name_specifier(),
                                 template_id.template_id().name(), template_id,
                                 {.typename_ = true, .class_name = true});
        else
            type = template_id_type(template_id);
        if (!type)
            return type.failure();
        named = *type;
    } else {
        Name name = context.name(id);
        Analysed<LookupResult> looked_up{LookupResult()};
        if (written.nested_name_specifier()) {
            auto qualified =
                qualifier(context, written.nested_name_specifier());
            if (!qualified)
                return qualified.failure();
            /* [temp.res]/5: of a dependent qualifier, the class the
               instantiation finds */
            if (qualified->dependent) {
                ElaboratedKeyword keyword = ElaboratedKeyword::Class;
                if (key == ClassKey::Union)
                    keyword = ElaboratedKeyword::Union;
                return Optional<Type>(context.dependent_name_type(
                    *qualified->dependent, name, {}, keyword));
            }
            Optional<QualifiedRegion> region = *qualified->region;
            looked_up = QualifiedNameRules(context).lookup(*region, name, id,
                                                           LookupFor::Type);
            if (looked_up && looked_up->empty())
                return not_found_in(context, id, *region,
                                    class_key_spelling(key));
        } else {
            looked_up =
                NameLookup(context, LookupFor::Type).unqualified(name, id);
        }
        if (!looked_up)
            return looked_up.failure();
        if (looked_up->empty())
            return Optional<Type>();
        Declaration found = *looked_up->first();
        /* (of a typedef-name in an inner region, which hides the class's
           name: clang's words below) */
        auto same_named = found.as_type_alias();
        bool hides = same_named && same_named->as_class() &&
                     found.scope().kind() == ScopeKind::Block &&
                     !(same_named->as_class()->scope() == found.scope());
        if (found.as_class())
            named = Type::of_class(found);
        else if (auto aliased = found.as_type_alias();
                 !hides && aliased && aliased->as_class() &&
                 aliased->as_class()->name() == name)
            /* ([dcl.typedef]/4: `typedef struct S S;`) */
            named = *aliased;
        else {
            Failed failed = Failed();
            /* [dcl.type.elab]/2: "If the identifier or simple-template-id
               resolves to a typedef-name ([dcl.typedef], [temp.names]), the
               elaborated-type-specifier is ill-formed." (clang's words) */
            if (found.as_type_alias())
                failed = context.ill_formed(
                    id, "dcl.type.elab",
                    "typedef '{}' cannot be referenced with the '{}' "
                    "specifier",
                    name, class_key_spelling(key));
            else
                failed = context.ill_formed(
                    written, "dcl.type.elab",
                    "use of '{}' with tag type that does not match previous "
                    "declaration",
                    name);
            context.note(found.where(), "declared here");
            return failed;
        }
    }
    auto class_ = named->as_class();
    if (!class_ && named->is_dependent())
        return named;
    if (!class_)
        return context.ill_formed(written, "dcl.type.elab",
                                  "elaborated type refers to a non-class type");
    /* [dcl.type.elab]/3: "The class-key or enum keyword present in the
       elaborated-type-specifier shall agree in kind with the declaration to
       which the name in the elaborated-type-specifier refers." (clang's
       words) */
    if ((key == ClassKey::Union) != (class_->key() == ClassKey::Union))
        return tag_mismatch(context, written, *class_);
    return named;
}

/* /3: a union named by struct or class, or a class by union (clang's words) */
Failed tag_mismatch(Context &context, syntax::ElaboratedClassSpecifier written,
                    Class named)
{
    Failed failed =
        context.ill_formed(syntax::class_key(written), "dcl.type.elab",
                           "use of '{}' with tag type that does "
                           "not match previous declaration",
                           named.name());
    context.note(named.where(), "previous use is here");
    return failed;
}

/* [temp.local]/6: "The name of a template-parameter shall not be redeclared
   within its scope (including nested scopes)" (clang's words) */
static bool is_template_parameter(Declaration d)
{
    auto own = d.as_template();
    return d.as_template_parameter() || (own && own->parameter_position());
}

static Checked no_template_parameter(Context &context, Location at, Name name)
{
    for (Optional<Scope> around = context.scope().enclosing(); around;
         around = around->enclosing()) {
        if (!around->is_template_parameters())
            continue;
        auto outer = around->find(name);
        if (!outer || !is_template_parameter(*outer))
            continue;
        Failed failed = context.ill_formed(
            at, "temp.local", "declaration of '{}' shadows template parameter",
            name);
        context.note(outer->where(), "template parameter is declared here");
        return failed;
    }
    return done;
}

Checked no_template_parameter(Context &context, SyntaxElement id)
{
    return no_template_parameter(context, context.location(id),
                                 context.name(id));
}

void redeclared_parameter(Context &context, Location at, Name name)
{
    if (!context.scope().is_templated())
        return;
    /* (one an inner declaration hides was redeclared by that) */
    for (Optional<Scope> around = context.scope();
         around && around->kind() != ScopeKind::Namespace;
         around = around->enclosing()) {
        auto found = around->find(name);
        if (!found)
            continue;
        if (is_template_parameter(*found))
            (void)no_template_parameter(context, at, name);
        return;
    }
}

static Analysed<Class> class_named(Context &context, SyntaxElement key_at,
                                   SyntaxElement id, ClassKey key,
                                   bool definition)
{
    Name name = context.name(id);
    redeclared_parameter(context, context.location(id), name);
    if (Checked own = type_after_using(context, id, name); !own)
        return own.failure();
    auto previous = context.scope().find(name);
    /* [basic.scope.hiding]/2: another name of the scope hides the class's,
       declared before it or now */
    if (previous && NameLookup::hides(*previous)) {
        /* ([basic.scope.declarative]/4: a structured binding "must be
           unique in its declarative region") */
        if (auto v = previous->as_variable(); v && v->binding())
            return context.ill_formed(id, "basic.scope.declarative",
                                      "redefinition of '{}'", name);
        previous = none_value;
        if (auto type = context.scope().class_or_enumeration(name))
            previous = LookupEntry(*type).target();
    }
    /* [namespace.memdef]/3: a class a friend declaration first declared,
       declared here */
    if (!previous)
        if (auto hidden = context.scope().hidden_class(name)) {
            context.reveal(*hidden);
            previous = *hidden;
        }
    if (!previous)
        return context.declare_class(context.location(id), name, key);
    auto earlier = previous->as_class();
    /* [dcl.typedef]/7: "a class or enumeration shall not be declared with
       the same name as a typedef-name that is declared in that scope and
       refers to a type other than the class or enumeration itself" */
    if (auto aliased = previous->as_type_alias()) {
        auto aliased_class = aliased->as_class();
        if (!aliased_class || aliased_class->name() != name) {
            Failed failed = context.ill_formed(
                id, "dcl.typedef",
                "definition of type '{}' conflicts with typedef of the same "
                "name",
                name);
            context.note(previous->where(), "'{}' declared here", name);
            return failed;
        }
        earlier = aliased_class;
    }
    if (!earlier)
        return context.ill_formed(id, "basic.scope.declarative",
                                  "redefinition as a different kind of "
                                  "entity");
    /* [dcl.type.elab]/3: "The class-key ... shall agree in kind with the
       declaration to which the name ... refers": union, or not */
    if ((key == ClassKey::Union) != (earlier->key() == ClassKey::Union))
        return context.ill_formed(key_at, "dcl.type.elab",
                                  "a class-key that does not agree with the "
                                  "class's declaration");
    /* [basic.def.odr]/1: "No translation unit shall contain more than one
       definition of any ... class type" */
    if (definition && earlier->is_defined())
        return context.ill_formed(id, "basic.def.odr",
                                  "redefinition of a class");
    if (Checked same = AccessRules(context).redeclared(id, *earlier); !same)
        return same.failure();
    /* [class.mem]/5: "A member shall not be declared twice in the
       member-specification, except that a nested class ... can be declared
       and then later defined" (clang: -Wredeclared-class-member) */
    if (!definition && context.scope().kind() == ScopeKind::Class) {
        context.extension_warning(context.location(id),
                                  "redeclared-class-member",
                                  "class member cannot be redeclared");
        context.note(earlier->where(), "previous declaration is here");
    }
    if (context.scope().is_block())
        context.declared_again(*earlier);
    if (Checked again = redeclared_in_module(context, id, *earlier); !again)
        return again.failure();
    return *earlier;
}

/* one base-specifier of `derived`, made a base of it; `written_before`
   counts those before it */
Checked DeclarationRules::base_specifier(
    Class derived, const syntax::BaseSpecifierParts &parts,
    OwnedArray<DependentBaseRecord> &dependent, uint32_t &written_before)
{
    if (parts.other ||
        (!parts.identifier && !parts.template_id && !parts.decltype_specifier))
        return context.not_yet(parts.at, "class.derived",
                               "this base-specifier");
    SyntaxElement named_at = parts.identifier;
    if (parts.template_id)
        named_at = parts.template_id;
    else if (parts.decltype_specifier)
        named_at = parts.decltype_specifier;
    MemberAccess access = MemberAccess::Public;
    if (derived.key() == ClassKey::Class)
        access = MemberAccess::Private;
    if (parts.access) {
        switch (parts.access.keyword()) {
        case StandardKeyword::Protected:
            access = MemberAccess::Protected;
            break;
        case StandardKeyword::Private:
            access = MemberAccess::Private;
            break;
        default:
            access = MemberAccess::Public;
            break;
        }
    }
    auto base_type = base_class_type(parts);
    if (!base_type)
        return base_type.failure();
    /* [temp.variadic]/5.2: "In a base-specifier-list; the pattern is a
       base-specifier." */
    bool packs = has_unexpanded_pack(context, *base_type);
    if (parts.ellipsis && !packs)
        return context.ill_formed(parts.ellipsis, "temp.variadic",
                                  "pack expansion does not contain any "
                                  "unexpanded parameter packs");
    if (!parts.ellipsis)
        if (Checked checked = expanded(context, *base_type,
                                       context.location(named_at), "base type");
            !checked)
            return checked.failure();
    if (parts.ellipsis)
        base_type = context.pack_expansion(*base_type);
    /* [ext:clang_builtin_templates]: a dedup pack of known types, each
       a base */
    if (parts.ellipsis)
        if (auto pack = base_type->as_pack_expansion())
            if (auto dedup = context.dedup_pack_of(*pack)) {
                OwnedArray<TemplateArgument> elements;
                if (TemplateRules(context).dedup_elements(*dedup, elements)) {
                    Failures failed;
                    for (const TemplateArgument &one : elements)
                        failed.add(add_base_class(derived, parts,
                                                  context.bound_type(one.type),
                                                  access, written_before));
                    if (failed)
                        return failed.failed();
                    return done;
                }
            }
    if (base_type->is_dependent() || is_dependent_base(derived, *base_type)) {
        dependent.append({.type = base_type->stored(),
                          .where = context.location(parts.at),
                          .access = access,
                          .virtual_ = parts.virtual_,
                          .position = written_before++});
        return done;
    }
    return add_base_class(derived, parts, *base_type, access, written_before);
}

/* [temp.dep.type]: a member class of a template that is not the current
   instantiation as `derived` sees it: an explicit specialization may give
   the member another definition */
bool DeclarationRules::is_dependent_base(Class derived, Type type)
{
    auto base = type.as_class();
    if (!base || !base->members().is_templated())
        return false;
    bool current = false;
    for (Optional<Scope> at = derived.members(); at; at = at->enclosing())
        current = current || *at == base->members();
    return !current;
}

/* [class.derived]/2: `type`, not dependent, a direct base of `derived` */
Checked DeclarationRules::add_base_class(
    Class derived, const syntax::BaseSpecifierParts &parts, Type type,
    MemberAccess access, uint32_t &written_before)
{
    SyntaxElement named_at = parts.identifier;
    if (parts.template_id)
        named_at = parts.template_id;
    else if (parts.decltype_specifier)
        named_at = parts.decltype_specifier;
    written_before++;
    Optional<Class> base = type.as_class();
    if (!base)
        return context.ill_formed(named_at, "class.derived",
                                  "expected class name");
    /* [class.derived]/2: "A class-or-decltype shall denote a (possibly
       cv-qualified) class type that is not an incompletely defined
       class" */
    uint32_t errors = context.errors();
    Checked made = TemplateRules(context).complete(*base);
    if (context.errors() != errors ||
        (!made && made.failure().why == Failure::Diagnosed))
        context.note(context.location(named_at),
                     "in instantiation of template class '{}' requested here",
                     Type::of_class(*base));
    if (!made)
        return made.failure();
    if (!base->is_defined() || base->lacks_subobject())
        derived.mark_lacking(context);
    if (!base->is_defined())
        return context.ill_formed(named_at, "class.derived",
                                  "base class has incomplete type");
    if (Checked may = direct_base(derived, *base, context.location(named_at));
        !may)
        return may.failure();
    context.add_base(derived, *base, access, context.location(parts.at),
                     parts.virtual_);
    return done;
}

/*
 * [class.derived]/1:
 *
 *     base-clause:
 *         : base-specifier-list
 *
 * each base-specifier a direct base class of `derived`, in order
 */
Checked DeclarationRules::base_clause(Class derived, BaseClause written)
{
    ScratchFrame<syntax::BaseSpecifierParts> specifiers(context.scratch);
    syntax::base_specifiers(written, &specifiers);
    /* [temp.dep.type]: a pattern's bases of dependent type, made bases
       at instantiation (their members not found before: [temp.dep]/3) */
    OwnedArray<DependentBaseRecord> dependent;
    uint32_t written_before = 0;
    /* [class.access]/7: "checking of base-specifiers must be deferred until
       the entire base-specifier-list has been seen", as the class's own */
    DeferredAccessCheck access(context);
    context.used_by.entity = Declaration(derived);
    context.used_by.region = derived.members();
    /* (each specifier's errors are its own) */
    Failures failed;
    for (syntax::BaseSpecifierParts parts : specifiers)
        failed.add(base_specifier(derived, parts, dependent, written_before));
    if (failed)
        return failed.failed();
    context.bases_complete(derived);
    if (!dependent.empty()) {
        ScratchFrame<DependentBaseRecord> made(context.scratch);
        for (DependentBaseRecord base : dependent)
            made.append(base);
        derived.add_dependent_bases(context, made);
    }
    return done;
}

/* [class.union]/2, [class.mi]/3, [class.pre]/5: whether the complete
   class `base` may be a direct base of `derived`, after those it has */
Checked DeclarationRules::direct_base(Class derived, Class base, Location at)
{
    /* [class.union]/2: "A union shall not have base classes.  A union
       shall not be used as a base class." */
    if (derived.key() == ClassKey::Union)
        return context.ill_formed(derived.where(), "class.union",
                                  "unions cannot have base classes");
    if (base.key() == ClassKey::Union)
        return context.ill_formed(at, "class.union",
                                  "unions cannot be base classes");
    /* [class.mi]/3: "A class shall not be specified as a direct base
       class of a derived class more than once" */
    for (BaseClass earlier : derived.bases())
        if (Declaration(earlier.base) == Declaration(base))
            return context.ill_formed(at, "class.mi",
                                      "base class '{}' specified more than "
                                      "once as a direct base class",
                                      Declaration(base));
    if (base.has_flexible_array_member())
        return context.ill_formed(at, "ext:gnu_zero_length_array",
                                  "base class '{}' has a flexible array member",
                                  Declaration(base));
    if (base.is_final()) {
        Failed failed = context.ill_formed(
            at, "class.pre", "base '{}' is marked 'final'", Declaration(base));
        context.note(base.where(), "'{}' declared here", Declaration(base));
        return failed;
    }
    return done;
}

/* [class.derived]/2: the type a base-specifier's class-or-decltype
   denotes: a class, or in a template a dependent type (a template
   parameter, a dependent simple-template-id) */
Analysed<Type>
DeclarationRules::base_class_type(const syntax::BaseSpecifierParts &parts)
{
    /* [class.name]: a class-or-decltype is no placeholder-type-specifier */
    if (parts.decltype_specifier.is(SyntaxKind::PlaceholderTypeSpecifier))
        return context.ill_formed(parts.decltype_specifier, "dcl.spec.auto",
                                  "'decltype(auto)' not allowed here");
    if (parts.decltype_specifier)
        return decltype_specifier(DecltypeSpecifier(parts.decltype_specifier));
    SyntaxElement identifier = parts.identifier;
    if (parts.template_id)
        identifier = parts.template_id.template_id().name();
    /* [temp.res]/5: "A qualified name used as the name in a
       class-or-decltype ... is implicitly assumed to name a type" */
    if (parts.nested_name_specifier) {
        auto named = type_named_in(
            NestedNameSpecifier(parts.nested_name_specifier), identifier,
            parts.template_id, {.typename_ = true, .class_name = true});
        if (!named)
            return named.failure();
        if (named->is_dependent() || parts.template_id)
            return *named;
    } else if (parts.template_id) {
        return template_id_type(parts.template_id);
    }
    return base_class(context, parts);
}

/* [class.derived]/2: "The class-or-decltype shall denote a (possibly
   cv-qualified) class type": the type-name looked up, after its
   nested-name-specifier in the region that names ([basic.lookup.qual]),
   else unqualified, non-type names ignored */
static Analysed<Type> base_class(Context &context,
                                 const syntax::BaseSpecifierParts &parts)
{
    Name name = context.name(parts.identifier);
    Optional<Declaration> found;
    if (parts.nested_name_specifier) {
        auto region = nested_name_specifier(
            context, NestedNameSpecifier(parts.nested_name_specifier));
        if (!region)
            return region.failure();
        auto looked_up = QualifiedNameRules(context).lookup(
            *region, name, parts.identifier, LookupFor::Type);
        if (!looked_up)
            return looked_up.failure();
        found = looked_up->first();
    } else {
        auto looked_up = NameLookup(context, LookupFor::Type)
                             .unqualified(name, parts.identifier);
        if (!looked_up)
            return looked_up.failure();
        /* [class.access]/5: one found in a class around, too (the
           injected-class-name of a base) */
        if (looked_up->naming())
            if (Checked checked = AccessRules(context).accessible_found(
                    context.location(parts.identifier), *looked_up);
                !checked)
                return checked.failure();
        found = looked_up->first();
    }
    if (!found)
        return context.ill_formed(parts.identifier, "class.derived",
                                  "expected class name");
    if (auto named = found->as_class())
        return Type::of_class(*named);
    if (found->as_template_parameter() == TemplateParameterKind::Type)
        return context.template_parameter_type(
            *found->template_parameter_position());
    /* (a typedef-name's cv-qualifiers are ignored, /2) */
    if (auto alias = found->as_type_alias())
        if (alias->is_dependent() || alias->as_class())
            return alias->unqualified();
    return context.ill_formed(parts.identifier, "class.derived",
                              "expected class name");
}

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
void DeclarationRules::member_specification(
    syntax::MemberSpecification written,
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
        /* [ext:gnu_extension_keyword]: it silences warnings of extensions */
        while (GnuExtensionDeclaration::accepts(e.kind()))
            e = syntax::extended(e);
        Optional<Declaration> before = context.scope().last();
        uint32_t refusals = context.refusals();
        uint32_t errors = context.errors();
        guide_access = access;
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
        MemberDeclaration(e).visit(Overloaded{
            [&](MemberDeclaration d) {
                /* (the parser's error: the class is analysed without it) */
                if (context.after_syntax_errors && syntax::in_error(d))
                    return;
                context.not_yet(d, syntax_kind_subclause(d.kind()),
                                syntax_kind_name(d.kind()));
            },
            [&](MemberSimpleDeclaration d) {
                if (!abbreviated_template(d).declared)
                    member_declaration(d);
            },
            [&](ClangFriendTypeDeclaration d) { friend_types(d); },
            /* [dcl.pre]/7: "An empty-declaration has no effect." */
            [&](EmptyDeclaration) {},
            [&](StaticAssertDeclaration d) {
                (void)static_assert_declaration(d);
            },
            /* [class.mem]/3: a member alias-declaration declares a member
               typedef-name */
            [&](AliasDeclaration d) { (void)alias_declaration(d); },
            /* [class.mem]/1: an opaque-enum-declaration is a
               member-declaration */
            [&](OpaqueEnumDeclaration d) { (void)opaque_enum_declaration(d); },
            /* [enum.udecl]/3: its enumerators become members */
            [&](UsingEnumDeclaration d) {
                (void)using_enum_declaration(
                    d, MemberAccessGiven{.access = access,
                                         .written = access_written});
            },
            /* [namespace.udecl] */
            [&](UsingDeclaration d) {
                (void)member_using_declaration(
                    d, MemberAccessGiven{.access = access,
                                         .written = access_written});
            },
            /* [temp.deduct.guide]/3: "for a member class template" */
            [&](DeductionGuide d) {
                ScratchFrame<TemplateParameter> none(context.scratch);
                deduction_guide(d, none, {});
            },
            [&](FunctionDefinition d) {
                AbbreviatedTemplate template_ = abbreviated_template(d);
                if (template_.body)
                    bodies->append(*template_.body);
                if (!template_.declared)
                    member_function_definition(d, bodies);
            },
            /* [temp.expl.spec]/3: in the class that declares the template */
            [&](ExplicitSpecialization d) {
                Optional<MemberFunctionBody> body;
                Restore<uint32_t> own(specialization_heads, 0);
                (void)explicit_specialization(d, body);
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
                if (auto body = member_template(d))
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
                    names_accessed(*c, access, access_written);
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
void DeclarationRules::member_declaration(
    syntax::MemberSimpleDeclaration written)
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
    auto type = decl_specifier_seq(written.decl_specifier_seq(),
                                   !declarators.empty(), flags);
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
        friend_declaration(written, *type, flags, declarators);
        return;
    }
    if (flags.anonymous) {
        (void)anonymous_object(*type, flags);
        return;
    }
    if (declarators.empty() && !constexpr_nothing(flags, *type))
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
    for (SyntaxElement member : declarators)
        member_declarator(member, syntax::member_requires_clause(written),
                          *type, flags);
}

void DeclarationRules::member_bit_field(
    SyntaxElement member, SyntaxElement gnu, AttributeEffects own,
    const syntax::MemberDeclaratorParts &parts, Type type,
    const DeclSpecifiers &flags)
{
    if (!not_member_function(flags) || !not_constinit(flags) ||
        !not_thread_local(flags) ||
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

void DeclarationRules::member_function_declarator(
    const DeclaratorMeaning &meaning, const DeclSpecifiers &flags,
    const VirtualSpecifiers &virtuals)
{
    Type type = meaning.type;
    if (!placeholder_of_virtual(flags, meaning))
        return;
    auto declared =
        member_function(meaning, type, flags.constexpr_,
                        flags.storage.kind == StorageClass::Static, virtuals);
    if (declared &&
        !noreturn_declared(meaning, flags.attributes, *declared, true))
        return;
    if (declared && flags.inline_)
        Function(*declared).mark_inline(context);
    if (declared)
        declared_explicit(*declared, flags);
}

/* [class.static.data]/3: a static data member's declaration in its class is
   not a definition (unless inline or constexpr) */
void DeclarationRules::static_member_declarator(
    const DeclaratorMeaning &meaning,
    const syntax::MemberDeclaratorParts &parts, const DeclSpecifiers &flags)
{
    Type type = meaning.type;
    Class in = *context.scope().owner()->as_class();
    if (!LocalClassRules(context).static_data_member(
            context.location(meaning.id), declared_name(meaning), in,
            class_key_spelling(in.key())))
        return;
    Restore<bool> in_class(static_member_declaration, true);
    auto variable =
        variable_definition(meaning.id, type, flags, parts.initializer);
    if (variable)
        (void)variable_effects(*variable, meaning.effects);
}

void DeclarationRules::data_member_declarator(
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
    }
    if (member_declared && overlapping)
        member_declared->mark_overlapping(context);
    /* (clang's thread-safety attributes: the locks are members too) */
    if (member_declared && meaning.effects.locks)
        deferred_initializers->append({.member = *member_declared,
                                       .initializer = {},
                                       .locks = meaning.effects.locks});
    /* [class.mem]/10: "A brace-or-equal-initializer shall appear only in
       the declaration of a data member" (it is its default member
       initializer), analysed once the class is complete */
    if (member_declared && parts.initializer) {
        context.await_member_initializer(*member_declared);
        deferred_initializers->append(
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
void DeclarationRules::member_declarator(SyntaxElement member,
                                         SyntaxElement requires_clause,
                                         Type type, const DeclSpecifiers &flags)
{
    SyntaxElement gnu = syntax::gnu_declarator(member);
    member = syntax::declarator_of_gnu(member);
    syntax::MemberDeclaratorParts parts{.declarator = member};
    /* [class.mem]/1: a bit-field's attribute-specifier-seq, after its
       identifier, appertains to it */
    SyntaxElement own_attributes;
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
                own_attributes = with.attribute_specifier_seq();
                virt_specifiers(parts.virt_specifiers, virtuals);
            },
        });
    if (parts.bit_field && flags.placeholder) {
        context.ill_formed(flags.placeholder, "dcl.spec.auto",
                           "'auto' not allowed in non-static struct member");
        return;
    }
    AttributeEffects own;
    if (!attributes(context, own_attributes, AttributeSubject::DataMember,
                    own) ||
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
        (void)typedef_name(parts.declarator, type, flags);
        return;
    }
    Restore<DeclaratorOf> of(declarator_of, declarator_of_member(flags));
    auto meaning = declarator(parts.declarator, type);
    if (!meaning)
        return;
    meaning = through_function_type(*meaning);
    if (!return_placeholder(flags, *meaning) ||
        !member_storage(context, flags.storage, meaning->function))
        return;
    meaning = constrained(requires_clause, *meaning);
    if (!meaning)
        return;
    meaning = entity_attributes(
        context, flags.attributes, flags.effects, gnu, *meaning,
        meaning->declared(true, flags.storage.kind == StorageClass::Static));
    if (!meaning)
        return;
    DeclaratorMeaning aligned = *meaning;
    if (!take_alias(aligned, type, flags.alias,
                    flags.storage.kind == StorageClass::Static))
        return;
    meaning = aligned;
    if (!meaning->function && !not_member_function(flags))
        return;
    if (!constructor_specifiers(flags, *meaning))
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
        if (!not_constinit(flags) || !not_thread_local(flags))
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
void DeclarationRules::property_member(
    DeclaratorMeaning meaning, Type type, const DeclSpecifiers &flags,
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
    context.declare_property(at, declared_name(meaning), type, get, put);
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
DeclarationRules::bit_field_width(const syntax::MemberDeclaratorParts &parts)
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
Analysed<Optional<int64_t>> DeclarationRules::width_value(Location at,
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
Checked DeclarationRules::check_bit_field(Location at, Name name, Type type,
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
DeclarationRules::unnamed_bit_field(const syntax::MemberDeclaratorParts &parts,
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
Checked DeclarationRules::bit_field(const syntax::MemberDeclaratorParts &parts,
                                    Type type, const DeclSpecifiers &flags,
                                    const SymbolAttributes &asked)
{
    SyntaxElement id = parts.declarator;
    if (!context.lays_out_bit_fields())
        return context.not_yet(parts.width, "class.bit",
                               "a bit-field of Microsoft's layout");
    if (!id)
        return unnamed_bit_field(parts, type, flags, asked);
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
    auto expression = bit_field_width(parts);
    if (!expression)
        return expression.failure();
    auto width = width_value(context.location(parts.width), *expression);
    if (!width)
        return width.failure();
    if (Checked checked = check_bit_field(context.location(id),
                                          context.name(id), type, *width);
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
        deferred_initializers->append(
            {.member = *declared, .initializer = parts.initializer});
    }
    return done;
}

/* [class.mem]/10: "A default member initializer ... is used to initialize
   the member in a constructor ... that does not have a mem-initializer
   for the member": its initialization of the member's type, as a
   variable's ([dcl.init]), `this` of the class */
static Checked default_member_initializer(Context &context,
                                          const DeferredInitializer &deferred)
{
    Class declaring = *deferred.member.scope().owner()->as_class();
    /* (an anonymous union's are analysed in the class it is a member of) */
    Class of = declaring;
    while (auto holder = of.anonymous_object()) {
        if (!holder->as_data_member())
            break;
        of = *holder->scope().owner()->as_class();
    }
    EnteredScope in(context, of.members());
    if (deferred.locks) {
        MemberInitializerScope scope(context, declaring);
        return lock_names(context, deferred.locks);
    }
    if (deferred.member.type().is_array_of_unknown_bound())
        return context.ill_formed(deferred.initializer, "dcl.array",
                                  "array bound cannot be deduced from a "
                                  "default member initializer");
    MemberInitializerScope scope(context, declaring);
    ClosureIndex closures = context.next_closure();
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Variable,
                  .written = deferred.initializer,
                  .default_member = true});
    InitializerChecks checks(context);
    auto value =
        initialization.initialize(deferred.member.type(), deferred.initializer);
    if (!value) {
        Instantiation state = Instantiation::Unsupported;
        if (value.failure().why == Failure::Diagnosed)
            state = Instantiation::Diagnosed;
        Specializations(context).instantiation(deferred.member, state);
        return value.failure();
    }
    if (Checked checked =
            expanded(context, *value, value->where(), "initializer");
        !checked)
        return checked.failure();
    if (of.local_type())
        LocalClassRules(context).initializer(*value, deferred.member.type());
    checks.keep(*value);
    context.default_member_initializer(deferred.member, *value);
    context.closures_written_in(closures, deferred.member, 0);
    return SourceLocationRules(context).bind_initializer(deferred.member);
}

/* [class.mfct]/1: "A member function may be defined in its class
   definition, in which case it is an inline member function" */
void DeclarationRules::member_function_definition(
    syntax::FunctionDefinition written,
    ScratchFrame<MemberFunctionBody> *bodies)
{
    /* [class.ctor]/1, /7: a constructor, of no decl-specifiers and no
       return type */
    DeclSpecifiers specifiers{.attributes = written.attribute_specifier_seq(),
                              .typeless = !written.decl_specifier_seq(),
                              .placeholder_allowed = true};
    Analysed<Type> return_type = Type::fundamental(FundamentalType::Void);
    type_unknown = false;
    if (written.decl_specifier_seq())
        return_type =
            decl_specifier_seq(written.decl_specifier_seq(), true, specifiers);
    if (!return_type && type_unknown)
        return_type = Type::fundamental(FundamentalType::Int);
    if (!return_type)
        return;
    Restore<DeclaratorOf> of(declarator_of, declarator_of_member(specifiers));
    auto meaning =
        declarator(syntax::function_declarator(written), *return_type);
    if (!meaning)
        return;
    /* [class.spaceship]/2: a defaulted <=> may return auto, deduced once
       the class is complete */
    bool deduced_order =
        written.function_body().defaulted() && meaning->function &&
        meaning->type.is_placeholder() &&
        declared_name(*meaning) ==
            Name::operator_of(PreprocessingOpOrPunc::Spaceship);
    carry_alias(meaning->type, specifiers.alias, true);
    if (!deduced_order && !return_placeholder(specifiers, *meaning))
        return;
    meaning = constrained(written.requires_clause(), *meaning);
    if (!meaning)
        return;
    /* [dcl.fct.def.general]/1: they appertain to the function */
    meaning = entity_attributes(context, written.attribute_specifier_seq(),
                                specifiers.effects, {}, *meaning,
                                AttributeSubject::Function);
    if (!meaning)
        return;
    if (!names_typeless(specifiers.typeless, *meaning)) {
        (void)no_constructor(*meaning);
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
        auto befriended = friend_function(
            *meaning, *context.scope().owner()->as_class(), specifiers, true);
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
            (void)defaulted_definition(written.function_body(), *befriended,
                                       *context.scope().owner()->as_class(),
                                       first);
            return;
        }
        if (!noreturn_declared(*meaning, written.attribute_specifier_seq(),
                               *befriended, true))
            return;
        if (written.function_body().deleted()) {
            (void)deleted_definition(written.function_body(), *befriended,
                                     befriended->where() !=
                                         context.location(meaning->id));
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
        !not_constinit(specifiers) ||
        !constructor_specifiers(specifiers, *meaning))
        return;
    VirtualSpecifiers virtuals{
        .virtual_ = specifiers.virtual_, .override_ = {}, .final_ = {}};
    virtuals.deleted_body = written.function_body().deleted();
    virt_specifiers(syntax::function_virt_specifiers(written), virtuals);
    auto declared = member_function(
        *meaning, meaning->type, specifiers.constexpr_,
        specifiers.storage.kind == StorageClass::Static, virtuals);
    if (!declared ||
        !noreturn_declared(*meaning, written.attribute_specifier_seq(),
                           *declared, true))
        return;
    Function(*declared).mark_inline(context);
    declared_explicit(*declared, specifiers);
    /* [dcl.fct.def.delete]/1: a member deleted in its class (its first
       declaration: [class.mem]/5 declares a member once) has no body to
       analyse once the class is complete */
    syntax::FunctionBody body = written.function_body();
    if (body.deleted()) {
        (void)deleted_definition(body, *declared, false);
        return;
    }
    if (body.defaulted()) {
        (void)defaulted_definition(body, *declared,
                                   *context.scope().owner()->as_class());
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
DeclarationRules::member_function(const DeclaratorMeaning &meaning,
                                  Type returns, ConstexprSpecifier constexpr_,
                                  bool static_, VirtualSpecifiers virtuals)
{
    SyntaxElement id = meaning.id;
    /* [class.free]/1, /5: "Any allocation function for a class T is a
       static member (even if not explicitly declared static)", and any
       deallocation function */
    static_ = static_ || context.name(id).is_allocation();
    if (!meaning.names_constructor && names_class(id)) {
        context.drop_parameters(meaning.parameters);
        return context.ill_formed(id, "class.ctor",
                                  "constructor cannot have a return type");
    }
    if (Checked checked = explicit_object_member(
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
    Name name = declared_name(meaning);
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
        if (Checked checked = operator_function(context.location(id), name,
                                                parameters, true, static_);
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
            auto same = same_constraint(*function, meaning);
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
    bind_default_arguments(declared, meaning.parameters);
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
        overrides = static_overrides_none(context, declared, of);
    else if (!meaning.names_constructor)
        overrides = virtual_function(id, declared, of, virtuals);
    if (!overrides)
        return overrides.failure();
    return declared;
}

/* [over.load]/2.2, /2.3: member functions of one parameter-type-list are
   overloads by their implicit object parameters, unless one is static or
   one has a ref-qualifier and the other has none */
Checked DeclarationRules::overloads_by_object(SyntaxElement id,
                                              Function earlier,
                                              ParameterList parameters,
                                              bool static_)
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

Name DeclarationRules::declared_name(const DeclaratorMeaning &meaning,
                                     SyntaxElement id)
{
    Name name = context.name(id);
    if (meaning.names_constructor)
        return Name::constructor_of(name);
    return name;
}

/* [class.dtor]/1: ~ followed by the class's injected-class-name */
static bool names_destructor(Context &context, const DeclaratorMeaning &meaning)
{
    DestructorTypeId destructor = syntax::destructor_declarator_id(meaning.id);
    if (!destructor)
        return false;
    /* (a member template's declarator is in its parameters' region, inside
       the class) */
    Scope around = context.scope();
    if (around.is_template_parameters())
        around = *around.enclosing();
    auto owner = around.owner();
    SyntaxElement id = destructor.identifier();
    if (!id && syntax::is_template_id(syntax::destroyed_name(destructor)))
        id = syntax::unqualified_name(syntax::destroyed_name(destructor)).name;
    return owner && owner->as_class() && id && id.is_identifier() &&
           context.name(id) == owner->name();
}

/* [class.ctor]/1: a member-declaration without decl-specifiers declares
   a constructor (each declarator one) */
void DeclarationRules::constructor_declaration(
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
    Restore<DeclaratorOf> of(declarator_of, DeclaratorOf::NonStaticMember);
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
            virt_specifiers(parts.virt_specifiers, virtuals);
            written_declarator = parts.declarator;
        }
        auto meaning = declarator(written_declarator,
                                  Type::fundamental(FundamentalType::Void));
        if (!meaning)
            continue;
        if (!names_typeless(true, *meaning)) {
            (void)no_constructor(*meaning);
            continue;
        }
        meaning = constrained(requires_clause, *meaning);
        if (!meaning)
            continue;
        meaning = entity_attributes(context, {}, own, gnu, *meaning,
                                    AttributeSubject::Function);
        if (!meaning)
            continue;
        auto declared =
            member_function(*meaning, meaning->type, {}, false, virtuals);
        if (declared)
            (void)noreturn_declared(*meaning, {}, *declared, true);
    }
}

DeclaratorOf
DeclarationRules::declarator_of_member(const DeclSpecifiers &specifiers)
{
    if (specifiers.friend_)
        return DeclaratorOf::Friend;
    if (specifiers.typedef_)
        return DeclaratorOf::Typedef;
    if (specifiers.storage.kind == StorageClass::Static)
        return DeclaratorOf::StaticMember;
    return DeclaratorOf::NonStaticMember;
}

/* [class.mem]/3: a member-declarator of an object type declares a
   non-static data member */
Analysed<DataMember> DeclarationRules::data_member(SyntaxElement id, Type type,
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
    if (Checked checked =
            no_reference_in_union(*context.scope().owner()->as_class(),
                                  context.location(id), name, type);
        !checked)
        return checked.failure();
    /* ([class.mem]/21 forbids the class's name only once it has a
       user-declared constructor: none is analysed yet) */
    /* [class.mem]/5: "A member shall not be declared twice in the
       member-specification" */
    if (auto earlier = context.scope().find(name);
        earlier && !earlier->as_class() && !earlier->as_enumeration())
        return context.ill_formed(id, "class.mem", "a member declared twice");
    return context.declare_data_member(context.location(id), name, type,
                                       mutable_);
}

bool DeclarationRules::names_typeless(bool typeless,
                                      const DeclaratorMeaning &meaning)
{
    if (!typeless || meaning.names_constructor)
        return true;
    return meaning.function && (context.name(meaning.id).is_conversion() ||
                                names_destructor(context, meaning));
}

/* [dcl.fct.spec]/3: explicit is a constructor's or conversion function's
   alone (clang's words); [dcl.type]/3: a declaration that declares no
   constructor or destructor has a type-specifier */
Checked
DeclarationRules::constructor_specifiers(const DeclSpecifiers &specifiers,
                                         const DeclaratorMeaning &meaning)
{
    bool conversion =
        meaning.function && context.name(meaning.id).is_conversion();
    bool static_ = specifiers.storage.kind == StorageClass::Static;
    if (conversion)
        return conversion_specifiers(specifiers, meaning.id);
    /* (or a destructor) */
    bool constructor = specifiers.typeless && !specifiers.only_qualifiers &&
                       names_typeless(true, meaning);
    if (constructor && static_) {
        const char *what = "constructor";
        if (context.name(meaning.id).is_destructor())
            what = "destructor";
        return context.ill_formed(specifiers.storage.at, "class.ctor",
                                  "{} cannot be declared 'static'", what);
    }
    if (specifiers.explicit_ &&
        (!constructor || context.name(meaning.id).is_destructor()))
        return context.ill_formed(specifiers.explicit_, "dcl.fct.spec",
                                  "'explicit' can only appear on non-static "
                                  "member functions");
    if (specifiers.only_qualifiers)
        return context.ill_formed(meaning.id, "dcl.type",
                                  "a type specifier is required for all "
                                  "declarations");
    if (specifiers.typeless && !constructor &&
        !(meaning.function && context.name(meaning.id).is_destructor()))
        return no_constructor(meaning);
    return done;
}

/* [class.ctor]/1, [class.dtor]/1: a declaration without a type-specifier
   whose declarator-id is no constructor's or destructor's of the class */
Failed DeclarationRules::no_constructor(const DeclaratorMeaning &meaning)
{
    if (DestructorTypeId destructor =
            syntax::destructor_declarator_id(meaning.id))
        return context.ill_formed(syntax::destroyed_name(destructor),
                                  "class.dtor",
                                  "expected the class name after '~' to name "
                                  "the enclosing class");
    return context.ill_formed(meaning.id, "dcl.type",
                              "a type specifier is required for all "
                              "declarations");
}

/* [dcl.constexpr]/1: "The constexpr specifier shall be applied only to the
   definition of a variable or variable template or the declaration of a
   function or function template" (clang's words of a declaration with no
   declarator) */
Checked DeclarationRules::constexpr_nothing(const DeclSpecifiers &specifiers,
                                            Type type)
{
    const char *written = "";
    const char *what = "";
    SyntaxElement at = specifiers.constexpr_.at;
    switch (specifiers.constexpr_.kind) {
    case ConstexprKind::None:
        if (!specifiers.constinit_)
            return done;
        at = specifiers.constinit_;
        written = "constinit";
        what = "variable";
        break;
    case ConstexprKind::Constexpr:
        written = "constexpr";
        what = "variable and function";
        break;
    case ConstexprKind::Consteval:
        written = "consteval";
        what = "function";
        break;
    }
    const char *kind = "";
    if (auto c = type.as_class())
        kind = class_key_spelling(c->key());
    else if (auto e = type.as_enumeration()) {
        kind = "enum";
        if (e->is_scoped())
            kind = "enum class";
    }
    if (*kind)
        return context.ill_formed(at, "dcl.constexpr", "{} cannot be marked {}",
                                  kind, written);
    return context.ill_formed(at, "dcl.constexpr",
                              "{} can only be used in {} declarations", written,
                              what);
}

void DeclarationRules::bind_default_arguments(Function declared,
                                              const FunctionParameters &list)
{
    if (!deferred_defaults || !list.scope)
        return;
    uint32_t left = 0;
    for (Parameter parameter : declared.parameters())
        if (parameter.has_default && !parameter.default_argument)
            left++;
    /* (the last ones recorded, but for those of a lambda-expression or a
       class in the parameters' types) */
    for (uint32_t i = deferred_defaults->size(); left && i-- > 0;) {
        DeferredDefault &pending = (*deferred_defaults)[i];
        if (!(pending.list == *list.scope))
            continue;
        pending.function = declared;
        pending.around = context.scope();
        left--;
    }
}

/* the class `scope`, a member's or a member template's parameters', is of
   is defined (not one that was refused) */
static bool in_defined_class(Scope scope)
{
    auto owner = scope.outside_template_parameters().owner();
    if (!owner)
        return true;
    auto c = owner->as_class();
    return !c || c->is_defined();
}

/* in the order they were written, those of nested classes and of friends
   among them */
void DeclarationRules::deferred_default_arguments(
    const OwnedArray<DeferredDefault> &pending)
{
    for (uint32_t i = 0; i < pending.size();) {
        if (pending[i].function && in_defined_class(*pending[i].around))
            i = function_default_arguments(pending, i);
        else
            i++;
    }
}

/* those of one function, from the `first` on: each analysed where the
   parameters up to its own are declared ([basic.scope.pdecl]/1), the later
   ones not yet; the first one of another function is returned */
uint32_t DeclarationRules::function_default_arguments(
    const OwnedArray<DeferredDefault> &pending, uint32_t first)
{
    Function function = *pending[first].function;
    /* ([temp.local]/6: a member template's in its parameters' region) */
    EnteredScope in_class(context, *pending[first].around);
    EnteredScope in(context, context.parameter_region());
    uint32_t next = first;
    uint32_t at = 0;
    for (Parameter parameter : function.parameters()) {
        if (parameter.name)
            (void)context.declare_variable(
                parameter.where, *parameter.name, parameter.type,
                {.duration = StorageDuration::Automatic,
                 .constexpr_ = false,
                 .internal = false,
                 .defined = true,
                 .inline_ = false});
        uint32_t i = at++;
        if (next == pending.size() || pending[next].parameter != i ||
            !(pending[next].function == Optional<Function>(function)))
            continue;
        ClosureIndex closures = context.next_closure();
        Restore<Optional<Context::DefaultArgumentOf>> analysed(
            context.argument_of,
            Context::DefaultArgumentOf{.function = function, .parameter = i});
        Restore<bool> consteval_(immediate_arguments,
                                 function.constexpr_kind() ==
                                     ConstexprKind::Consteval);
        /* (a recovery point) */
        if (auto value =
                default_argument(pending[next].initializer, parameter.type))
            context.set_default_argument(function, i, *value);
        context.closures_written_in(closures, function,
                                    function.parameters().size() - i);
        next++;
    }
    /* (a parameter met again: the rest is another run) */
    return std::max(next, first + 1);
}

} // namespace cplusplus::sema2
