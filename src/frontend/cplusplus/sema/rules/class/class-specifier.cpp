/*
 * class-specifier.cpp: [class.pre] class definitions, [class.derived] their
 * base-clauses, [dcl.type.elab] a class declared by an elaborated-type-specifier.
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
module;

#include <stddef.h>
#include <stdint.h>

module cplusplus;

import :internal;
import :rules_template;
import :rules_class;
import :context;
import :rules_overload;
import :rules_declaration;
import :rules_basic;
import :rules_initialization;
import :rules_expression;

extern "C++" {

namespace cplusplus::sema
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
/* [class.pre]: the class a declaration of this name declares, new or
   redeclared */
static Analysed<Class> class_named(Context &context, SyntaxElement key_at,
                                   SyntaxElement id, ClassKey key,
                                   bool definition);

/* #pragma vtordisp's value where `at` is */
ConstructionDisplacement ClassRules::displacement(SyntaxElement at)
{
    switch (context.layout_pragmas(at).displacement) {
    case 0:
        return ConstructionDisplacement::Never;
    case 1:
        return ConstructionDisplacement::Overridden;
    case 2:
        return ConstructionDisplacement::Always;
    default:
        return ConstructionDisplacement::Unsaid;
    }
}

/* ... for a class or class template that may be declared before: in cl.exe a
   later declaration's replaces 0, and 2 replaces the default */
ConstructionDisplacement ClassRules::displacement(SyntaxElement at,
                                                  Declaration declared)
{
    ConstructionDisplacement here = displacement(at);
    ConstructionDisplacement before = declared.symbol_attributes().displacement;
    if (declared.where() == context.location(at))
        return here;
    if (before == ConstructionDisplacement::Never) {
        if (here == ConstructionDisplacement::Unsaid)
            return ConstructionDisplacement::Default;
        return here;
    }
    bool defaults = before == ConstructionDisplacement::Unsaid ||
                    before == ConstructionDisplacement::Default;
    if (defaults && here == ConstructionDisplacement::Always)
        return here;
    return before;
}

/* [class.pre]/2: in a class-head, "The optional attribute-specifier-seq
   appertains to the class", and so does GNU's after the class-specifier
   ([ext:gnu_attributes]): of what they ask, its alignment */
Checked ClassRules::class_attributes(syntax::ClassSpecifier written,
                                     AttributeEffects &effects,
                                     Optional<Template> pattern_of,
                                     SyntaxElement among)
{
    LayoutPragmas pragmas = context.layout_pragmas(written);
    if (pragmas.unknown)
        return context.not_yet(written, "cpp.pragma",
                               "a class in a region of a layout pragma other "
                               "than #pragma pack");
    effects.symbol.alignment_limit = pragmas.alignment_limit;
    if (!pragmas.alignment_limit)
        effects.symbol.alignment_limit = context.packing();
    effects.symbol.displacement = displacement(written);
    SyntaxElement name = written.class_head().identifier();
    if (!name)
        name = written.class_head().class_head_name();
    effects.symbol.nullable =
        context.nullable_class(written.class_head(), name);
    context.class_head_assertions.clear();
    /* (may_alias of a union, as libstdc++'s std::function has, says nothing new) */
    const size_t may_alias = context.may_alias.size();
    if (Checked checked =
            attributes(context, written.class_head().attribute_specifier_seq(),
                       AttributeSubject::Class, effects);
        !checked)
        return checked;
    if (pragmas.ms_struct &&
        effects.symbol.bit_field_units == BitFieldUnits::Unsaid)
        effects.symbol.bit_field_units = BitFieldUnits::SameSize;
    if (class_key(syntax::class_key(written.class_head())) == ClassKey::Union)
        context.may_alias.truncate(may_alias);
    if (pattern_of) {
        /* (a class template's declarations are the template's) */
        if (SyntaxElement id = written.class_head().identifier())
            if (Checked same = same_abi_tag(
                    context, *pattern_of, effects.symbol, context.location(id));
                !same)
                return same;
        if (Checked checked =
                template_attributes(written, name, *pattern_of, true, effects);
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
    rest.guid = none_value;
    rest.take_back(SymbolRequest::Excluded);
    rest.take_back(SymbolRequest::Unavailable);
    rest.unavailable_message = none_value;
    if (!rest.asks_nothing())
        return no_effects(context, effects);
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
    aligned.packed = after.symbol.packed;
    aligned.trivial_abi = after.symbol.trivial_abi;
    aligned.bit_field_units = after.symbol.bit_field_units;
    effects.symbol.merge(aligned);
    if (auto dependent = after.symbol.dependent_alignment)
        add_dependent_alignment(context, effects.symbol,
                                context.expression(*dependent));
    return done;
}

/* [ext:clang_predefined_names]: the typedef-names preferred_name's
   arguments name, looked up where they are written (one that names no
   typedef-name is ignored, as an attribute that names nothing here) */
void ClassRules::preferred_names(Template of, const AttributeEffects &effects)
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

/* [ext:gnu_attributes]: `asked` of the symbols of the members of a class
   template by a declaration after its definition: what the definition has, or
   ignored */
Checked ClassRules::attributes_after_definition(SyntaxElement at,
                                                Declaration defined,
                                                const SymbolAttributes &asked)
{
    SymbolAttributes both = defined.symbol_attributes();
    both.inherit_symbols(asked);
    SymbolAttributes has = defined.symbol_attributes();
    if (both == has)
        return done;
    if ((has.visibility != SymbolVisibility::Unsaid &&
         has.visibility != both.visibility) ||
        (has.type_visibility != SymbolVisibility::Unsaid &&
         has.type_visibility != both.type_visibility))
        return context.ill_formed(at, "ext:gnu_attributes",
                                  "visibility does not match previous "
                                  "declaration");
    context.warning(context.location(at), "ignored-attributes",
                    "attribute declaration must precede definition");
    context.note(defined.where(), "previous definition is here");
    return done;
}

/* [ext:gnu_attributes]: what the attributes of a class template's
   declaration ask of the template, taken from `effects`; of one that is no
   definition its alignment too, which the definition's must be
   ([dcl.align]/6: "every defining declaration of that entity shall specify
   an equivalent alignment") */
Checked ClassRules::template_attributes(SyntaxElement at, SyntaxElement id,
                                        Template of, bool definition,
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
        /* (of several, their strictest is known in an instantiation alone:
           [impl.clang], accepted) */
        bool several = (first && first->kind() == ExpressionKind::BracedList) ||
                       (second && second->kind() == ExpressionKind::BracedList);
        if (!several && (same == Equivalence::Different ||
                         before.alignment != effects.symbol.alignment))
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
    asked.displacement = displacement(id, of);
    effects.symbol.displacement = ConstructionDisplacement::Unsaid;
    if (definition)
        effects.symbol.displacement = asked.displacement;
    asked.no_specializations = effects.symbol.no_specializations;
    asked.no_specializations_message =
        effects.symbol.no_specializations_message;
    /* [ext:gnu_attributes]: what a declaration says of the members' symbols
       is the definition's too */
    if (definition)
        effects.symbol.inherit_symbols(before);
    else {
        asked.inherit_symbols(before);
        /* ([impl.clang]: what follows the definition is not given to it) */
        if (!of.pattern())
            asked.inherit_symbols(effects.symbol);
        else if (Checked checked = attributes_after_definition(
                     at, *of.pattern(), effects.symbol);
                 !checked)
            return checked;
        effects.symbol.drop_symbols();
    }
    /* ([impl.clang]: the last declaration's, not all of them) */
    if (!(asked == of.symbol_attributes()) || asked.advice.any())
        context.set_symbol_attributes(of, asked);
    effects.symbol.no_specializations = false;
    effects.symbol.no_specializations_message = none_value;
    /* (no explicit instantiation names a class template with its class) */
    effects.symbol.take_back(SymbolRequest::Excluded);
    return done;
}

void ClassRules::note_displacement(SyntaxElement id, Declaration declared)
{
    SymbolAttributes asked = declared.symbol_attributes();
    asked.displacement = displacement(id, declared);
    if (!(asked == declared.symbol_attributes()))
        context.set_symbol_attributes(declared, asked);
}

/* [ext:gnu_zero_length_array] [impl.clang]: a member of an array of unknown
   bound, a flexible array member, ends its class (a union's members may all
   be), its elements' destruction runs no code, and the class it ends in has
   one too */
Checked ClassRules::flexible_array_members(Context &context, Class defined)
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

Analysed<Class> ClassRules::class_specifier(syntax::ClassSpecifier written,
                                            Optional<Template> pattern_of,
                                            SyntaxElement among)
{
    syntax::ClassHead head = written.class_head();
    AttributeEffects effects;
    if (Checked checked = class_attributes(written, effects, pattern_of, among);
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
    if (pattern_of &&
        SpecializationRules(rules, place).respecializes(*pattern_of)) {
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
    if (!pattern_of)
        effects.symbol.displacement = displacement(id, *defined);
    /* [temp.dep.type]/1: its members name the current instantiation */
    if (pattern_of)
        pattern_of->set_pattern(context, *defined);
    if (Checked same = same_abi_tag(context, *defined, effects.symbol,
                                    context.location(id));
        !same)
        return same.failure();
    if (Checked same =
            same_guid(context, *defined, effects.symbol, context.location(id));
        !same)
        return same.failure();
    defined->add_symbol_attributes(context, effects.symbol, true);
    defined->add_pragma_visibility(context, context.location(id));
    return class_body(written, *defined);
}

/* [dcl.align]/6: "every defining declaration of that entity shall specify
   an equivalent alignment" as an earlier declaration's */
Checked ClassRules::same_alignment(SyntaxElement at, Class of,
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
ClassRules::member_class_definition(syntax::ClassSpecifier written,
                                    ClassKey key,
                                    const AttributeEffects &effects)
{
    syntax::QualifiedClassHeadName qualified =
        syntax::qualified_class_head_name(
            ClassHeadName(written.class_head().class_head_name()));
    SyntaxElement id = qualified.class_name;
    SyntaxElement head = written.class_head().class_head_name();
    /* (`template class X<int> {}`: clang's words) */
    if (place.explicit_instantiation &&
        (SimpleTemplateId::accepts(head.kind()) ||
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
        /* [basic.scope.hiding]/2: found where another member of the name
           hides it, as in an elaborated-type-specifier */
        auto found = QualifiedNameRules(context).lookup(*region, name, id,
                                                        LookupFor::Type);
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
        if (declared && place.specialization_heads == 0 && !place.heads)
            if (Checked counted =
                    SpecializationRules(rules, place)
                        .template_headers(declared->scope(), false, id);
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
    rules.qualified_in_own_namespace(id, declared->scope());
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
    if (place.heads) {
        around = TemplateDeclarationRules(rules, place).head_scope(around);
        context.enclose_members(*declared, around);
    }
    EnteredScope in(context, around);
    SymbolAttributes asked = effects.symbol;
    asked.displacement = displacement(id, *declared);
    declared->add_symbol_attributes(context, asked, true);
    declared->add_pragma_visibility(context, context.location(id));
    return class_body(written, *declared);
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
Analysed<Class> ClassRules::class_body(syntax::ClassSpecifier written,
                                       Class defined)
{

    if (auto key = class_key(syntax::class_key(written.class_head())))
        context.defined_with_key(defined, *key);
    ImmediateAccess immediate(context);
    syntax::ClassHead head = written.class_head();
    /* (a specialization's template-id, which the names of its members'
       functions spell: [ext:clang_predefined_names]) */
    if (SyntaxElement named = head.class_head_name()) {
        SyntaxElement id = named;
        if (!SimpleTemplateId::accepts(named.kind()))
            id = syntax::qualified_class_head_name(ClassHeadName(named))
                     .class_name;
        if (id && id.is_node() && SimpleTemplateId::accepts(id.kind()))
            context.keep_declaration(defined.where(), context.kept_syntax(id));
    }
    /* [class.pre]/5: "If a class is marked with the class-virt-specifier
       final and it appears as a class-or-decltype in a base-clause, the
       program is ill-formed" (the base-clause's check) */
    if (SyntaxElement virt = syntax::class_virt_specifier(head);
        virt &&
        (context.spells(virt, "final") || context.spells(virt, "__final")))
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
    /* [ext:gnu_attributes]: of its class-head's annotations */
    for (const Context::StatementAssertion &annotation :
         context.class_head_assertions)
        context.keep_static_assert(
            annotation.at,
            {.condition = annotation.condition, .written = annotation.written});
    context.class_head_assertions.clear();
    ScratchFrame<MemberFunctionBody> bodies(context.scratch);
    /* [class.mem]/6: the default arguments, exception specifications,
       initializers and bodies of a nested class are complete-class contexts
       of the enclosing class too: they wait for the outermost class */
    DeferredMembers own;
    OwnedArray<Context::DeferredDiagnosis> diagnoses;
    bool nested = place.deferred.has_value();
    Optional<DeferredMembers &> outermost = place.deferred;
    Optional<OwnedArray<Context::DeferredDiagnosis> &> outer_diagnoses =
        context.pending_diagnoses;
    if (!nested) {
        outermost = own;
        outer_diagnoses = diagnoses;
    }
    DeferredMembers::OfClass initializers(*outermost);
    {
        Restore<Optional<OwnedArray<Context::DeferredDiagnosis> &>> diagnosed(
            context.pending_diagnoses, outer_diagnoses);
        if (written.member_specification())
            MemberRules(rules, outermost)
                .member_specification(written.member_specification(), &bodies);
    }
    if (Checked equality =
            ComparisonRules(context, defined).declare_equality(defined);
        !equality)
        return equality.failure();
    if (Checked laid_out = flexible_array_members(context, defined); !laid_out)
        return laid_out.failure();
    /* [class.mem]/7: "A class is considered a completely-defined object
       type (or complete type) at the closing } of the class-specifier." */
    members_named_as_class(context, defined);
    SpecialMemberRules(context).inherit_constructors(defined);
    ClassCompletion(context).complete(defined);
    keep_names_around(context, defined);
    AllocationRules(context).completed_class_deallocation(defined);
    VirtualFunctionRules(context).completed(defined);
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
    /* [class.union.anon]/4: at most one of a union's variant members has a
       default member initializer (clang's words) */
    if (Checked one = initializers.one_variant(context, defined); !one)
        return one.failure();
    initializers.keep();
    /* (before the initializers and bodies, whose calls use them) */
    if (!nested) {
        own.default_arguments(rules);
        own.exceptions(rules);
        EnableIfRules(context).deferred_diagnoses(diagnoses);
        VirtualFunctionRules(context).nested_exceptions_no_laxer(defined);
        own.initializers(context);
        constexpr_defaulted(context, defined);
    }
    if (Checked compared = ComparisonRules(context, defined).define(defined);
        !compared)
        return compared.failure();
    if (nested) {
        for (MemberFunctionBody deferred : bodies)
            place.deferred->await(deferred);
        return defined;
    }
    /* [class.mem]/6: a function body is a complete-class context: analysed
       once the class is complete */
    own.nested_bodies(rules);
    for (MemberFunctionBody deferred : bodies)
        DeferredMembers::analyse(rules, deferred, context.scope());
    return defined;
}

/* [class.mem]/20: "every static data member of class T" shall have a name
   different from T; /21: "In addition, if class T has a user-declared
   constructor, every non-static data member of class T shall have a name
   different from T." (clang's words, each a recovery point) */
void ClassRules::members_named_as_class(Context &context, Class defined)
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

/* [basic.scope.pdecl]/7.2: `written`, which found `named`, declares it in the
   nearest namespace of a unit that has nothing of that name before it: not
   when a namespace around has another, which the lookup finds then */
void ClassRules::would_declare(syntax::ElaboratedClassSpecifier written,
                               Class named)
{
    SyntaxElement id = written.identifier();
    Scope region = context.scope().namespace_or_block();
    if (!id || written.nested_name_specifier() ||
        region.kind() != ScopeKind::Namespace ||
        !(Declaration(named).scope() == region))
        return;
    for (auto around = region.enclosing(); around; around = around->enclosing())
        if (!context.lookup_in(*around, context.name(id)).empty())
            return;
    EnteredScope entered(context, region);
    context.declared_again(named, context.location(id));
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
ClassRules::elaborated_class(syntax::ElaboratedClassSpecifier written,
                             bool declaration_alone)
{
    auto key = class_key(syntax::class_key(written));
    /* [temp.explicit]/4: "If the explicit instantiation is for a class or
       member class, the elaborated-type-specifier in the declaration
       shall include a simple-template-id" */
    if (key && place.explicit_instantiation && written.simple_template_id() &&
        !written.nested_name_specifier()) {
        AttributeEffects effects;
        if (Checked checked =
                attributes(context, written.attribute_specifier_seq(),
                           AttributeSubject::Class, effects);
            !checked)
            return checked.failure();
        if (!effects.symbol.without_visibility().asks_nothing())
            if (Checked checked = no_effects(context, effects); !checked)
                return checked.failure();
        auto type = TemplateArgumentRules(rules).template_id_type(
            written.simple_template_id());
        if (type && !type->as_class())
            return context.not_yet(written, "temp.explicit",
                                   "an explicit instantiation of this type");
        if (type)
            type->as_class()->add_symbol_attributes(context, effects.symbol);
        return type;
    }
    /* ([ext:microsoft_declspec]: `struct __declspec(uuid("...")) C *p;` gives
       the class its GUID; nothing else is asked there) */
    SyntaxElement attributes_written = written.attribute_specifier_seq();
    bool names_guid =
        attributes_written && syntax::is_declspec(attributes_written);
    if (!key || (attributes_written && !declaration_alone && !names_guid))
        return context.not_yet(written, "dcl.type.elab",
                               "this elaborated-type-specifier");
    /* [dcl.type.elab]/1: of `class-key attribute-specifier-seq identifier
       ;` alone, they appertain to the class */
    AttributeEffects effects;
    if (Checked checked = attributes(context, written.attribute_specifier_seq(),
                                     AttributeSubject::Class, effects);
        !checked)
        return checked.failure();
    if (names_guid && !declaration_alone &&
        !(effects.symbol == SymbolAttributes{.guid = effects.symbol.guid}))
        return context.not_yet(written, "dcl.type.elab",
                               "this elaborated-type-specifier");
    effects.symbol.nullable =
        context.nullable_class(written, written.identifier());
    /* (trivial_abi or _Nullable on a declaration alone is the class's,
       however it is later defined) */
    SymbolAttributes others =
        effects.symbol.without_visibility().without_alignment();
    others.trivial_abi = false;
    others.nullable = false;
    others.signs_vtable = none_value;
    others.guid = none_value;
    if (!others.asks_nothing())
        if (Checked checked = no_effects(context, effects); !checked)
            return checked.failure();
    /* [dcl.type.elab]/1: "If an elaborated-type-specifier is the sole
       constituent of a declaration, the declaration is ill-formed unless it
       is an explicit specialization, an explicit instantiation or it has
       one of the following forms: class-key attribute-specifier-seq_opt
       identifier ;" (clang's words) */
    if (declaration_alone && written.nested_name_specifier() &&
        !place.explicit_instantiation)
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
        if (effects.symbol.alignas_ && declared->is_defined())
            if (Checked same = same_alignment(written, *declared, effects);
                !same)
                return same.failure();
        if (Checked same = same_abi_tag(context, *declared, effects.symbol,
                                        context.location(written.identifier()));
            !same)
            return same.failure();
        if (Checked same = same_guid(context, *declared, effects.symbol,
                                     context.location(written.identifier()));
            !same)
            return same.failure();
        declared->add_symbol_attributes(context, effects.symbol);
        /* (asked only when there is something to add: a unit that names the
           class alone may not have its definition) */
        SymbolAttributes placed = declared->symbol_attributes();
        placed.displacement = displacement(written.identifier(), *declared);
        bool adds =
            !(placed == declared->symbol_attributes()) ||
            context.pragma_visibility(context.location(written.identifier())) !=
                SymbolVisibility::Unsaid;
        if (adds && !declared->is_defined()) {
            note_displacement(written.identifier(), *declared);
            declared->add_pragma_visibility(
                context, context.location(written.identifier()));
        }
        return Type::of_class(*declared);
    }
    auto found = elaborated_class_found(written, *key);
    if (!found)
        return found.failure();
    if (*found) {
        /* ([ext:gnu_attributes]: an explicit instantiation's) */
        auto named = (*found)->as_class();
        if (named && context.watch())
            would_declare(written, *named);
        if (place.explicit_instantiation && named)
            named->add_symbol_attributes(context, effects.symbol);
        else if (names_guid && named) {
            if (Checked same = same_guid(context, *named, effects.symbol,
                                         context.location(written));
                !same)
                return same.failure();
            named->add_symbol_attributes(context,
                                         {.guid = effects.symbol.guid});
        }
        return **found;
    }
    /* [basic.scope.pdecl]/7.2: "the identifier is declared in the smallest
       namespace or block scope that contains the declaration" */
    EnteredScope entered(context, context.scope().namespace_or_block());
    auto declared = class_named(context, syntax::class_key(written),
                                written.identifier(), *key, false);
    if (!declared)
        return declared.failure();
    note_displacement(written.identifier(), *declared);
    declared->add_symbol_attributes(context, {.guid = effects.symbol.guid});
    return Type::of_class(*declared);
}

/* [basic.lookup.elab]: the class an elaborated-type-specifier names, "ignoring
   any non-type names"; none: an unqualified identifier that names nothing
   declared, or a name [namespace.memdef]/3's friend declarations do not
   consider (the caller declares it) */
Analysed<Optional<Type>>
ClassRules::elaborated_class_found(syntax::ElaboratedClassSpecifier written,
                                   ClassKey key)
{
    Optional<Type> named;
    SyntaxElement id = written.identifier();
    if (SimpleTemplateId template_id = written.simple_template_id()) {
        id = template_id;
        Analysed<Type> type(Type::fundamental(FundamentalType::Void));
        if (written.nested_name_specifier())
            type = rules.type_named_in(written.nested_name_specifier(),
                                       template_id.template_id().name(),
                                       template_id,
                                       {.typename_ = true, .class_name = true});
        else
            type = TemplateArgumentRules(rules).template_id_type(template_id);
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
    bool renamed = false;
    for (Optional<Scope> around = context.scope().enclosing();
         around && !renamed; around = around->enclosing()) {
        if (!around->is_template_parameters())
            continue;
        renamed = around->renames_parameters();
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
    bool renamed = false;
    for (Optional<Scope> around = context.scope();
         around && around->kind() != ScopeKind::Namespace;
         around = around->enclosing()) {
        if (around->is_template_parameters()) {
            if (renamed)
                return;
            renamed = around->renames_parameters();
        }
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
    else
        context.declared_again(*earlier, context.location(id));
    if (definition)
        context.declared_again(*earlier, context.location(id),
                               PrefixWatch::Again::Defines);
    if (Checked again = redeclared_in_module(context, id, *earlier); !again)
        return again.failure();
    return *earlier;
}

/* one base-specifier of `derived`, made a base of it; `written_before`
   counts those before it */
Checked ClassRules::base_specifier(Class derived,
                                   const syntax::BaseSpecifierParts &parts,
                                   OwnedArray<DependentBaseRecord> &dependent,
                                   uint32_t &written_before)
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
                        failed.add(BaseClassRules(context).add_base_class(
                            derived, parts, context.bound_type(one.type),
                            access, written_before));
                    if (failed)
                        return failed.failed();
                    return done;
                }
            }
    if (base_type->is_dependent() ||
        BaseClassRules(context).is_dependent_base(derived, *base_type)) {
        dependent.append({.type = base_type->stored(),
                          .where = context.location(parts.at),
                          .access = access,
                          .virtual_ = parts.virtual_,
                          .position = written_before++});
        return done;
    }
    return BaseClassRules(context).add_base_class(derived, parts, *base_type,
                                                  access, written_before);
}

/* [temp.dep.type]: a member class of a template that is not the current
   instantiation as `derived` sees it: an explicit specialization may give
   the member another definition */
bool BaseClassRules::is_dependent_base(Class derived, Type type)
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
Checked BaseClassRules::add_base_class(Class derived,
                                       const syntax::BaseSpecifierParts &parts,
                                       Type type, MemberAccess access,
                                       uint32_t &written_before)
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
        (!made && made.failure().why == Failure::Diagnosed &&
         !base->has_lost_members()))
        context.note(context.location(named_at),
                     "in instantiation of template class '{}' requested here",
                     Type::of_class(*base));
    if (!made)
        return made.failure();
    if (!base->is_defined() || base->lacks_subobject())
        derived.mark_lacking(context);
    if (is_undefined_specialization(*base))
        return incomplete_variable_type(context, context.location(named_at),
                                        Type::of_class(*base));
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
Checked ClassRules::base_clause(Class derived, BaseClause written)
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
Checked BaseClassRules::direct_base(Class derived, Class base, Location at)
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
ClassRules::base_class_type(const syntax::BaseSpecifierParts &parts)
{
    /* [class.name]: a class-or-decltype is no placeholder-type-specifier */
    if (parts.decltype_specifier.is(SyntaxKind::PlaceholderTypeSpecifier))
        return context.ill_formed(parts.decltype_specifier, "dcl.spec.auto",
                                  "'decltype(auto)' not allowed here");
    if (parts.decltype_specifier)
        return rules.decltype_specifier(
            DecltypeSpecifier(parts.decltype_specifier));
    SyntaxElement identifier = parts.identifier;
    if (parts.template_id)
        identifier = parts.template_id.template_id().name();
    /* [temp.res]/5: "A qualified name used as the name in a
       class-or-decltype ... is implicitly assumed to name a type" */
    if (parts.nested_name_specifier) {
        auto named = rules.type_named_in(
            NestedNameSpecifier(parts.nested_name_specifier), identifier,
            parts.template_id, {.typename_ = true, .class_name = true});
        if (!named)
            return named.failure();
        if (named->is_dependent() || parts.template_id)
            return *named;
    } else if (parts.template_id) {
        return TemplateArgumentRules(rules).template_id_type(parts.template_id);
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
    if (Checked usable =
            available(context, context.location(parts.identifier), *found);
        !usable)
        return usable.failure();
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

} // namespace cplusplus::sema

} // extern "C++"
