/*
 * declarator.cpp: [dcl.decl] Declarators, [dcl.fct] Functions.
 *
 *     declarator:
 *         ptr-declarator
 *         noptr-declarator parameters-and-qualifiers trailing-return-type
 *     noptr-declarator:
 *         declarator-id attribute-specifier-seq_opt
 *         noptr-declarator parameters-and-qualifiers
 *         noptr-declarator [ constant-expression_opt ] attribute-specifier-seq_opt
 *         ( ptr-declarator )
 *     parameters-and-qualifiers:
 *         ( parameter-declaration-clause ) cv-qualifier-seq_opt
 *             ref-qualifier_opt noexcept-specifier_opt attribute-specifier-seq_opt
 *
 * ([dcl.meaning] is the meaning of a declarator)
 */
module;

#include <array>
#include <stdint.h>
#include <utility>

module cplusplus;

import :internal;
import :rules_class;
import :rules_template;
import :syntax;
import :rules_overload;
import :rules_declaration;
import :context;
import :rules_expression;
import :rules_basic;
import :model;
import :rules_conversion;
import :rules_initialization;

extern "C++" {

namespace cplusplus::sema
{

/* [dcl.array]: a noptr-declarator's `[ ]` suffixes, from `first` */
static Checked declarator_suffixes(
    Context &context, ScratchFrame<syntax::DeclaratorSuffix> &suffixes,
    SyntaxElement &entity, Optional<AttributeEffects &> effects = none_value);
static Analysed<Type> member_pointer(Context &context,
                                     syntax::PtrOperator written,
                                     NestedNameSpecifier of_class, Type member);
/* `declared`: the declarator-id the array suffix is of ({} in an
   abstract declarator) */
static Analysed<Type> variable_length_array(Context &context,
                                            SyntaxElement bound,
                                            Expression prvalue, Type element,
                                            SyntaxElement declared);

/* [ext:clang_float16]: "__fp16 ... cannot be used as function argument or
   return types" but on arm64 ([impl.clang]) */
static bool half_by_value(const Context &context, Type type)
{
    return type.fundamental_type() == FundamentalType::Fp16 &&
           context.is_x86_64();
}

/* the name `written` declares: an identifier, a destructor's class-name, or
   an operator-function-id or a conversion-function-id ({}: none);
   `template_ids`: a template-id's too */
static SyntaxElement declarator_name(QualifiedId written, bool template_ids)
{
    SyntaxElement identifier = written.identifier();
    /* [temp.expl.spec]/15: a specialization's template-id */
    if (SyntaxElement id = syntax::template_declarator_id(written);
        id && template_ids)
        identifier = syntax::unqualified_name(id).name;
    /* [class.dtor]/1: ~ class-name, the destructor's name */
    DestructorTypeId destructor = syntax::destructor_declarator_id(written);
    if (destructor)
        identifier = destructor.identifier();
    if (destructor && !identifier &&
        syntax::is_template_id(syntax::destroyed_name(destructor)))
        identifier =
            syntax::unqualified_name(syntax::destroyed_name(destructor)).name;
    /* [over.oper]/1 (of co_await not yet) */
    if (OperatorFunctionId op = syntax::operator_declarator_id(written);
        op && (syntax::operator_function_operator(op) ||
               syntax::allocation_function_words(op)))
        identifier = op;
    if (ConversionFunctionId conversion =
            syntax::conversion_declarator_id(written))
        identifier = conversion;
    return identifier;
}

/* the template-id `id` as the declarator-id of what is neither instantiated,
   specialized nor befriended: a constructor's, or of a template no
   specialization of which may be declared so (the errors) */
Checked DeclarationRules::template_id_declared(QualifiedId written,
                                               SyntaxElement id)
{
    /* [class.ctor]/1: C::C<T> is no declarator-id of a constructor */
    {
        ScratchFrame<SyntaxElement> names(context.scratch);
        syntax::nested_name_components(written.nested_name_specifier(), &names);
        if (!names.empty() &&
            (names.back().is_token() ||
             SimpleTemplateId::accepts(names.back().kind()))) {
            SyntaxElement last = names[names.size() - 1];
            if (!last.is_token())
                last = SimpleTemplateId(last).template_id().name();
            if (context.name(last) ==
                context.name(syntax::unqualified_name(id).name))
                return context.ill_formed(id, "class.ctor",
                                          "a constructor's declarator-id "
                                          "shall not be a template-id");
        }
    }
    SyntaxElement name = syntax::unqualified_name(id).name;
    if (!context.in_template() || !name)
        return done;
    auto region =
        nested_name_specifier(context, written.nested_name_specifier(), true);
    if (!region)
        return region.failure();
    auto found =
        QualifiedNameRules(context).lookup(*region, context.name(name), name);
    Optional<Template> of;
    if (found && found->first())
        of = found->first()->as_template();
    if (!of || of->templated() == DeclarationKind::Function)
        return unspecialized(id, name);
    return done;
}

/* the region `region` of `written`'s nested-name-specifier is a namespace, or
   a class that is complete or being defined */
Checked DeclarationRules::declarator_region(QualifiedId written,
                                            SyntaxElement identifier,
                                            const QualifiedRegion &region,
                                            bool befriends)
{
    /* [temp.inst]/2: a specialization's member named needs it complete */
    if (region.kind() == QualifiedRegion::Kind::Class)
        if (Checked made = TemplateRules(context).complete(
                *region.members().owner()->as_class());
            !made)
            return made;
    /* [class.mfct]/2: "a member function definition that appears outside
       of the class definition shall appear in a namespace scope enclosing
       the class definition" (the loop below); [dcl.meaning]/1: the class
       is complete there, its members declared; [class.friend]/5: a
       friend may be a member of the class being defined */
    if (region.kind() == QualifiedRegion::Kind::Class &&
        !(befriends && region.members().encloses(context.scope())) &&
        !region.members().owner()->as_class()->is_defined())
        return context.ill_formed(written, "dcl.meaning",
                                  "incomplete type '{}' named in nested name "
                                  "specifier",
                                  *region.members().owner());
    if (region.kind() == QualifiedRegion::Kind::Enumeration) {
        Declaration enumeration = *region.owner();
        if (!enumeration.as_enumeration()->is_defined())
            return context.ill_formed(written, "dcl.meaning",
                                      "incomplete type '{}' named in nested "
                                      "name specifier",
                                      enumeration);
        return context.ill_formed(identifier, "dcl.meaning",
                                  "nested name specifier '{}' for declaration "
                                  "does not refer into a class, class template "
                                  "or class template partial specialization",
                                  enumeration);
    }
    return done;
}

/* `nominated`, whose member `name` the scope `here` declares, if `here`
   encloses it ([namespace.memdef]/2) */
Analysed<Scope> DeclarationRules::enclosed_by(Scope here, Scope nominated,
                                              SyntaxElement identifier,
                                              Name name)
{
    for (Optional<Scope> s = nominated; s; s = s->enclosing())
        if (*s == here)
            return nominated;
    /* [dcl.meaning]/1: ::f in a namespace names the global scope, which
       no namespace encloses (clang's words) */
    if (!nominated.enclosing())
        return context.ill_formed(identifier, "namespace.memdef",
                                  "definition or redeclaration of '{}' cannot "
                                  "name the global scope",
                                  name);
    /* clang: "cannot define or redeclare 'v' here because namespace 'M'
       does not enclose namespace 'N'" (the global namespace encloses
       every one) */
    return context.ill_formed(identifier, "namespace.memdef",
                              "cannot define or redeclare '{}' here because "
                              "namespace '{}' does not enclose namespace '{}'",
                              name, *here.owner(), *nominated.owner());
}

/* [dcl.meaning]/1: "When the declarator-id is qualified, the declaration
   shall refer to a previously declared member of the class or namespace
   to which the qualifier refers (or, in the case of a namespace, of an
   element of the inline namespace set of that namespace ([namespace.def]))
   or to a specialization thereof"; [namespace.memdef]/2: "Members of a
   named namespace can also be defined outside that namespace by explicit
   qualification ([namespace.qual]) of the name being defined, provided
   that the entity being defined was already declared in the namespace and
   the definition appears after the point of declaration in a namespace
   that encloses the declaration's namespace."  [basic.scope.namespace]:
   the names after the declarator-id are looked up from the namespace, so
   the caller analyses the declaration in it.  (A member of a class, and
   one declared in an inline namespace of the one named, wait.) */
Analysed<Scope> DeclarationRules::declarator_qualifier(QualifiedId written,
                                                       QualifiedOf declared)
{
    bool befriends = declared == QualifiedOf::Friend;
    SyntaxElement identifier =
        declarator_name(written, declared != QualifiedOf::Declaration ||
                                     context.friend_declarator);
    if (SyntaxElement id = syntax::template_declarator_id(written);
        !identifier && id)
        if (Checked named = template_id_declared(written, id); !named)
            return named.failure();
    if (!identifier)
        return context.not_yet(written, "dcl.meaning",
                               "a qualified declarator-id of another "
                               "unqualified-id");
    auto region =
        nested_name_specifier(context, written.nested_name_specifier(), true);
    if (!region)
        return region.failure();
    /* (in a templated definition, the parameters' scope is around it) */
    Scope here = context.scope().outside_template_parameters();
    if (Checked checked =
            declarator_region(written, identifier, *region, befriends);
        !checked)
        return checked.failure();
    if (declared == QualifiedOf::Declaration ||
        declared == QualifiedOf::Templated ||
        declared == QualifiedOf::Specialization)
        qualified_in_own_namespace(identifier, region->members());
    Scope nominated = region->members();
    /* [dcl.meaning]/1: a friend's may be a member of any class or
       namespace */
    if (befriends) {
        /* [impl.clang] (the closure type's members are unspecified,
           [expr.prim.lambda.closure]/2) */
        if (region->kind() == QualifiedRegion::Kind::Class &&
            region->members().owner()->as_class()->is_closure())
            return context.ill_formed(identifier, "class.friend",
                                      "a member of a lambda should not be the "
                                      "target of a friend declaration");
        return nominated;
    }
    /* [dcl.attr.deprecated]/4: a member of a deprecated class is declared, its
       return type in front of its name too */
    if (region->kind() == QualifiedRegion::Kind::Class &&
        region->members().owner()->use_advice().deprecated)
        context.deprecated_place.deprecated = true;
    /* [impl.clang] */
    bool specialized = declared == QualifiedOf::Specialization;
    if (region->kind() == QualifiedRegion::Kind::Class &&
        (specialized || declared == QualifiedOf::Instantiation) &&
        region->members().owner()->as_class()->is_closure()) {
        const char *how = "instantiated";
        if (specialized)
            how = "specialized";
        return context.ill_formed(identifier, "temp.expl.spec",
                                  "a member of a lambda should not be "
                                  "explicitly {}",
                                  how);
    }
    /* [dcl.meaning]/1: "The nested-name-specifier of a qualified
       declarator-id shall not begin with a decltype-specifier." */
    if (syntax::begins_with_decltype(written.nested_name_specifier()))
        context.ill_formed(identifier, "dcl.meaning",
                           "a 'decltype' specifier cannot be used in a "
                           "declarative nested name specifier");
    if (region->kind() == QualifiedRegion::Kind::Class)
        member_not_exported(context, identifier);
    if (here.is_block())
        return context.ill_formed(identifier, "dcl.meaning",
                                  "definition or redeclaration of '{}' not "
                                  "allowed inside a function",
                                  context.name(identifier));
    if (here.kind() != ScopeKind::Namespace)
        return context.not_yet(written, "dcl.meaning",
                               "a qualified declarator-id outside namespace "
                               "scope");
    Name name = context.name(identifier);
    if (syntax::destructor_declarator_id(written))
        name = Name::destructor_of(name);
    auto found = QualifiedNameRules(context).lookup(*region, name, identifier);
    if (!found)
        return found.failure();
    /* [class.qual]/2: the class's own name names its constructor */
    if (found->is_injected())
        found = LookupResult();
    /* [namespace.def]/7: a member of an element of the inline namespace
       set, declared through the enclosing namespace */
    if (region->kind() != QualifiedRegion::Kind::Class) {
        ScratchFrame<Scope> declaring(context.scratch);
        NameLookup(context).declaring(nominated, name, declaring);
        /* (the namespace itself before its inline ones: a declaration of
           its own is met first; one of theirs that the declaration matches
           instead is refused, decided_in_inline_set) */
        bool own = !declaring.empty() && declaring[0] == nominated;
        if (declaring.size() > 1 && !own)
            return context.not_yet(identifier, "dcl.meaning",
                                   "a member that several namespaces of an "
                                   "inline namespace set declare");
        if (declaring.size() == 1 && !own)
            nominated = declaring[0];
    }
    return enclosed_by(here, nominated, identifier, name);
}

Checked decided_in_inline_set(Context &context, SyntaxElement id, Name name)
{
    Scope here = context.scope();
    if (here.kind() != ScopeKind::Namespace)
        return done;
    ScratchFrame<Scope> declaring(context.scratch);
    NameLookup(context).declaring(here, name, declaring);
    for (Scope other : declaring)
        if (other != here)
            return context.not_yet(id, "dcl.meaning",
                                   "a function of an inline namespace whose "
                                   "name the enclosing namespace of the set "
                                   "declares too");
    return done;
}

/* clang: "no member named 'q' in namespace 'N'" for a variable, "out-of-line
   definition of 'g' does not match any declaration in namespace 'N'" for
   a function */
Failed
DeclarationRules::no_previous_declaration(const DeclaratorMeaning &meaning,
                                          bool function, bool definition)
{
    SyntaxElement id = meaning.id;
    Scope here = context.scope();
    Name name = declared_name(meaning);
    if (!function) {
        Optional<QualifiedRegion> region;
        if (auto owner = here.owner(); owner && owner->as_class())
            region = QualifiedRegion::of_class(*owner->as_class());
        else if (owner)
            region = QualifiedRegion::of_namespace(*owner->as_namespace());
        else
            region = QualifiedRegion::global(here);
        if (syntax::is_template_id(id))
            id = syntax::unqualified_name(id).name;
        return not_found_in(context, id, *region, "member");
    }
    if (Checked decided = decided_in_inline_set(context, id, name); !decided)
        return decided.failure();
    DiagnosticText written;
    context.format(written, "{}", name);
    if (ConversionFunctionId conversion = syntax::conversion_declarator_id(id))
        if (auto type =
                ConversionFunctionRules(*this).conversion_type(conversion))
            context.format(written, " {}", *type);
    const char *what = "declaration";
    if (definition)
        what = "definition";
    /* clang: "out-of-line definition of 'f' does not match any
       declaration in 'C'" */
    if (auto owner = here.owner(); owner && owner->as_class())
        return context.ill_formed(id, "dcl.meaning",
                                  "out-of-line {} of '{}' does not match any "
                                  "declaration in '{}'",
                                  what, written.text(), *owner);
    if (auto owner = here.owner())
        return context.ill_formed(id, "dcl.meaning",
                                  "out-of-line {} of '{}' does not match any "
                                  "declaration in namespace '{}'",
                                  what, written.text(), *owner);
    return context.ill_formed(id, "dcl.meaning",
                              "out-of-line {} of '{}' does not match any "
                              "declaration in the global namespace",
                              what, written.text());
}

Checked entity_attributes(Context &context, SyntaxElement leading,
                          const AttributeEffects &specified, SyntaxElement gnu,
                          DeclaratorMeaning &meaning, AttributeSubject subject)
{
    /* OPTIMIZATION: most entities have no attributes */
    if (!leading && !gnu && !meaning.attributes && specified.is_untouched() &&
        meaning.effects.is_untouched())
        return done;
    AttributeEffects effects = specified;
    if (Checked checked = attributes(context, leading, subject, effects);
        !checked)
        return checked.failure();
    /* (DeclarationRules::decl_specifier_seq took them) */
    (void)effects.take_vector();
    (void)effects.take_space();
    uint32_t before_declarator = effects.condition_count;
    if (Checked checked =
            attributes(context, meaning.attributes, subject, effects);
        !checked)
        return checked.failure();
    effects.merge(meaning.effects);
    if (Checked checked = gnu_declarator(context, gnu, effects); !checked)
        return checked.failure();
    meaning.effects = effects;
    if (CallingConvention convention = meaning.effects.take_convention();
        convention != CallingConvention::Standard) {
        if (meaning.function) {
            meaning.parameters.convention = convention;
        } else if (auto type =
                       context.with_convention(meaning.type, convention)) {
            meaning.type = *type;
        } else {
            context.warning(context.location(meaning.id), "ignored-attributes",
                            "'{}' attribute only applies to function types",
                            convention_attribute(convention));
        }
    }
    if (effects.condition_count || effects.diagnose_count)
        if (Checked checked = EnableIfRules(context).declared(
                effects, before_declarator, meaning);
            !checked)
            return checked.failure();
    if (meaning.function && (effects.symbol.init_priority ||
                             effects.symbol.asks(SymbolRequest::NoDestroy)))
        return context.ill_formed(effects.at, "ext:gnu_attributes",
                                  "this attribute applies only to variables");
    /* (clang's words) */
    if (!meaning.function && effects.noreturn)
        return context.ill_formed(effects.noreturn, "ext:clang_c11_noreturn",
                                  "'_Noreturn' can only appear on functions");
    /* ([impl.clang]: from _MSC_VER 1933 on, which the target's is) */
    if (context.microsoft_layout() && effects.microsoft_constexpr &&
        effects.constexpr_specifier) {
        const char *word = "constexpr";
        if (effects.constexpr_specifier.is(StandardKeyword::Consteval))
            word = "consteval";
        return context.ill_formed(effects.microsoft_constexpr,
                                  "dcl.attr.grammar",
                                  "attribute 'msvc::constexpr' cannot be "
                                  "applied to the {} function '{}'",
                                  word, context.name(meaning.id));
    }
    if (effects.object_size)
        context.warning(context.location(effects.at), "ignored-attributes",
                        "'pass_object_size' attribute only applies to "
                        "parameters");
    if (!meaning.function && effects.diagnose_count)
        context.warning(context.location(effects.at), "ignored-attributes",
                        "'diagnose_if' attribute only applies to functions");
    /* [dcl.align]/1 */
    if (meaning.function && effects.symbol.alignas_)
        return context.ill_formed(effects.at, "dcl.align",
                                  "'alignas' attribute only applies to "
                                  "variables, data members and tag types");
    if (meaning.function && effects.symbol.dependent_alignment)
        return context.not_yet(effects.at, "ext:gnu_attributes",
                               "a function's alignment that depends on a "
                               "template's arguments");
    if (AttributeEffects::VectorSize vector = meaning.effects.take_vector();
        vector.at) {
        if (meaning.function)
            return context.not_yet(vector.at, "ext:gnu_vector_size",
                                   "a vector attribute of a function");
        if (vector.columns)
            return matrix_of_no_typedef(context, vector.at);
        auto type = vector_type(context, vector, meaning.type);
        if (!type)
            return type.failure();
        meaning.type = *type;
    }
    if (AttributeEffects::AddressSpace space = meaning.effects.take_space();
        space.at) {
        if (meaning.function)
            return context.not_yet(space.at, "ext:clang_address_space",
                                   "an address space of a function");
        auto type = in_address_space(context, space, meaning.type);
        if (!type)
            return type.failure();
        meaning.type = *type;
    }
    if (!effects.mode)
        return done;
    if (meaning.function)
        return context.not_yet(effects.mode, "ext:gnu_attributes",
                               "a mode attribute of a function");
    auto type = type_of_mode(context, effects.mode, meaning.type);
    if (!type)
        return type.failure();
    meaning.type = *type;
    return done;
}

/* [dcl.fct]/21, [temp.param]/17: parameters alone are packs */
static Failed pack_not_allowed(Context &context, SyntaxElement at)
{
    return context.ill_formed(at, "temp.variadic",
                              "only function and template parameters can be "
                              "parameter packs");
}

/* [dcl.meaning]/1: "A declarator contains exactly one declarator-id; it
   names the identifier that is declared."  [dcl.meaning]/4: in a
   declaration T D, the declarator D gives its declarator-id a type made
   from T, from the outside in: [dcl.meaning]/5, D an unadorned
   identifier: "the type of this identifier is T"; /6, D of the form
   ( D1 ): "the contained declarator-id has the same type as ... T D1";
   [dcl.ptr]/1, D of the form * cv D1: D1's is "cv pointer to T";
   [dcl.fct]/1, D of the form D1 ( parameter-declaration-clause ) ...:
   "function of (parameter-type-list) ... returning T" */
Analysed<DeclaratorMeaning> DeclarationRules::declarator(SyntaxElement written,
                                                         Type specified,
                                                         DeclaratorPlace place)
{
    /* [class.conv.fct]/1 (clang's words, and its recovery: the function is
       declared without them) */
    if (auto wrapped = syntax::wrapped_conversion(written); wrapped.function) {
        const char *instead = "put the complete type after 'operator'";
        if (wrapped.needs_name && context.scope().is_template_parameters())
            instead = "use an alias template to declare the conversion";
        else if (wrapped.needs_name)
            instead = "use a typedef to declare the conversion";
        context.ill_formed(written, "class.conv.fct",
                           "cannot specify any part of a return type in the "
                           "declaration of a conversion function; {}",
                           instead);
        written = wrapped.function;
    }
    auto meaning = composed_declarator(written, specified, false, place);
    if (meaning && meaning->id.is_identifier() && !context.friend_declarator &&
        place.of != DeclaratorOf::Friend)
        redeclared_parameter(context, context.location(meaning->id),
                             context.name(meaning->id));
    if (!meaning)
        return meaning;
    meaning.in_place().place = place;
    if (!context.pack_named)
        return meaning;
    const char *what = "declaration type";
    if (place.of == DeclaratorOf::NonStaticMember && !meaning->function)
        what = "data member type";
    SyntaxElement at = meaning->id;
    if (!at)
        at = written;
    if (Checked checked =
            expanded(context, meaning->type, context.location(at), what);
        !checked) {
        context.drop_parameters(meaning->parameters);
        return checked.failure();
    }
    /* (its type is the function's return type) */
    if (meaning->function)
        for (Parameter parameter : context.parameter_list(meaning->parameters))
            if (Checked checked = expanded(context, parameter.type,
                                           context.location(at), what);
                !checked) {
                context.drop_parameters(meaning->parameters);
                return checked.failure();
            }
    return meaning;
}

Analysed<DeclaratorMeaning>
DeclarationRules::composed_declarator(SyntaxElement written, Type specified,
                                      bool composed, DeclaratorPlace place)
{
    if (written.is_identifier())
        return DeclaratorMeaning{.id = written,
                                 .type = specified,
                                 .function = false,
                                 .parameters = {}};
    if (written.is_token())
        return context.not_yet(written, "dcl.meaning", "this declarator-id");
    return syntax::Declarator(written).visit(Overloaded{
        [&](syntax::Declarator d) -> Analysed<DeclaratorMeaning> {
            return context.not_yet(d, "dcl.decl", "this declarator");
        },
        [&](SuffixedDeclarator d) -> Analysed<DeclaratorMeaning> {
            /* [ext:gnu_attributes]: an attribute after the `(` is of the type
               the declarator in the parentheses is given */
            uint32_t of_type = syntax::parenthesis_attributes(d);
            SyntaxElement inner = syntax::parenthesized_declarator(d);
            if (of_type && !inner)
                return context.not_yet(syntax::parenthesis_attribute(d, 0),
                                       "ext:gnu_attributes",
                                       "a type attribute of this declarator");
            for (uint32_t i = 0; i < of_type; i++) {
                AttributeEffects made;
                if (Checked taken = type_making_attributes(
                        context, syntax::parenthesis_attribute(d, i), made);
                    !taken)
                    return taken.failure();
                auto vector =
                    vector_type(context, made.take_vector(), specified);
                if (!vector)
                    return vector.failure();
                auto type =
                    in_address_space(context, made.take_space(), *vector);
                if (!type)
                    return type.failure();
                specified = *type;
            }
            if (inner)
                return composed_declarator(inner, specified, composed, place);
            if (syntax::declares_pack(d) && !place.pack)
                return pack_not_allowed(context, d);
            ScratchFrame<syntax::DeclaratorSuffix> suffixes(context.scratch);
            syntax::declarator_suffixes(d, &suffixes);
            SyntaxElement entity;
            AttributeEffects effects = no_attribute_effects;
            if (Checked known =
                    declarator_suffixes(context, suffixes, entity, effects);
                !known)
                return known.failure();
            if (d.parameters_and_qualifiers() && suffixes.size() != 1) {
                /* [dcl.array]/1: an array's element "shall not be ... a
                   function type"; [dcl.fct]/11: "Functions shall not
                   have a return type of type array or function" */
                if (suffixes[0].kind == syntax::DeclaratorSuffix::Kind::Array)
                    return context.ill_formed(suffixes[0].start, "dcl.array",
                                              "an array of functions");
                if (suffixes[1].kind == syntax::DeclaratorSuffix::Kind::Array)
                    return context.ill_formed(suffixes[1].start, "dcl.fct",
                                              "a function returning an array");
                return context.ill_formed(suffixes[1].start, "dcl.fct",
                                          "a function returning a function");
            }
            if (!d.parameters_and_qualifiers()) {
                auto array = array_suffixes(
                    suffixes, syntax::declarator_id(SyntaxElement(d)),
                    specified);
                if (!array)
                    return array.failure();
                auto meaning =
                    composed_declarator(syntax::declarator_before_parameters(d),
                                        *array, true, place);
                if (!meaning)
                    return meaning;
                DeclaratorMeaning &with = meaning.in_place();
                if (entity)
                    with.attributes = entity;
                with.effects.merge(effects);
                with.pack = with.pack || syntax::declares_pack(d);
                return meaning;
            }
            SyntaxElement d1 = syntax::declarator_before_parameters(d);
            /* [dcl.fct]/11: "Functions shall not have a return type of
               type array or function" (one a typedef-name names, or an
               enclosing declarator made: `int (f())(int)`) */
            if (specified.as_array())
                return context.ill_formed(d1, "dcl.fct",
                                          "a function returning an array");
            if (specified.as_function_type())
                return context.ill_formed(d1, "dcl.fct",
                                          "a function returning a function");
            if (half_by_value(context, specified))
                return context.ill_formed(
                    d1, "ext:clang_float16",
                    "function return value cannot have __fp16 type; did you "
                    "forget * ?");
            /* [dcl.fct]/13: "Types shall not be defined in return or parameter
               types." */
            if (Checked checked = defines_no_type(
                    place.specifiers, "the result type of a function");
                !checked)
                return checked.failure();
            if (Checked checked =
                    no_deduced_class(d1, specified, "function returning");
                !checked)
                return checked.failure();
            auto parameters = parameters_and_qualifiers(
                d.parameters_and_qualifiers(), declares_function(d1, place),
                place, effects);
            if (!parameters)
                return parameters.failure();
            auto meaning =
                declared_function(d, d1, d.parameters_and_qualifiers(),
                                  specified, *parameters, place);
            if (!meaning)
                return meaning;
            DeclaratorMeaning &with = meaning.in_place();
            with.names_constructor =
                with.function && SyntaxRef(d).has(SyntaxFact::Constructor);
            with.effects.merge(effects);
            return meaning;
        },
        [&](TrailingReturnDeclarator d) -> Analysed<DeclaratorMeaning> {
            return trailing_return_declarator(d, specified, composed, place);
        },
        [&](PointerDeclarator d) -> Analysed<DeclaratorMeaning> {
            AttributeEffects passed = no_attribute_effects;
            auto made = ptr_operator(d.ptr_operator(), specified, composed,
                                     passed, place.parameter);
            if (!made)
                return made.failure();
            /* (the inner declarator, or the declarator-id as a token) */
            SyntaxElement inner = d.ptr_declarator();
            if (!inner)
                inner = d.identifier();
            auto meaning = composed_declarator(inner, *made, true, place);
            if (!meaning)
                return meaning;
            DeclaratorMeaning &with = meaning.in_place();
            /* (they change nothing where a function is not declared) */
            if (!with.function) {
                passed.symbol.always_inline = false;
                passed.symbol.take_back(SymbolRequest::Noinline);
                passed.settle();
            }
            with.effects.merge(passed);
            return meaning;
        },
        [&](PackDeclaratorId d) -> Analysed<DeclaratorMeaning> {
            if (!place.pack)
                return pack_not_allowed(context, d);
            SyntaxElement id = syntax::pack_declarator_id(d);
            return DeclaratorMeaning{.id = id,
                                     .type = specified,
                                     .function = false,
                                     .parameters = {},
                                     .pack = true};
        },
        [&](QualifiedId d) -> Analysed<DeclaratorMeaning> {
            /* (its nested-name-specifier is declarator_qualifier's, read
               before the declarator) */
            if (!place.qualified) {
                if (SyntaxElement own = extra_qualification(d))
                    return composed_declarator(own, specified, composed, place);
                /* [dcl.meaning]/1 (clang's words) */
                if (context.scope().outside_template_parameters().kind() ==
                    ScopeKind::Class)
                    return qualified_member(d);
                if (place.of == DeclaratorOf::Typedef)
                    return context.ill_formed(d.nested_name_specifier(),
                                              "dcl.typedef",
                                              "typedef declarator cannot be "
                                              "qualified");
                SyntaxElement id = d.identifier();
                if (!id)
                    id = d;
                if (place.of == DeclaratorOf::Exception)
                    return context.ill_formed(id, "dcl.meaning",
                                              "exception declarator cannot be "
                                              "qualified");
                if (place.of == DeclaratorOf::Parameter)
                    return context.ill_formed(id, "dcl.meaning",
                                              "parameter declarator cannot be "
                                              "qualified");
                return context.not_yet(d, "dcl.meaning", "a qualified name");
            }
            SyntaxElement id = d.identifier();
            if (reads_template_id(place) && !id)
                id = syntax::template_declarator_id(d);
            return DeclaratorMeaning{.id = id,
                                     .type = specified,
                                     .function = false,
                                     .parameters = {}};
        },
        [&](DestructorTypeId d) -> Analysed<DeclaratorMeaning> {
            return context.not_yet(d, "class.dtor", "a destructor");
        },
        [&](OperatorFunctionId d) -> Analysed<DeclaratorMeaning> {
            /* ([dcl.fct]/12: a typedef of function type declares one) */
            if (specified.as_function_type() &&
                place.of != DeclaratorOf::Typedef &&
                place.of != DeclaratorOf::Parameter)
                return DeclaratorMeaning{.id = d,
                                         .type = specified,
                                         .function = false,
                                         .parameters = {}};
            return names_no_function(d, context.name(d), place.of);
        },
        [&](LiteralOperatorId d) -> Analysed<DeclaratorMeaning> {
            return names_no_function(d, context.name(d), place.of);
        },
        [&](ConversionFunctionId d) -> Analysed<DeclaratorMeaning> {
            auto to = ConversionFunctionRules(*this).conversion_type(d);
            if (!to)
                return to.failure();
            return names_no_function(d, Name::conversion_function(), place.of,
                                     *to);
        },
        [&](SimpleTemplateId d) -> Analysed<DeclaratorMeaning> {
            if (reads_template_id(place))
                return DeclaratorMeaning{.id = d,
                                         .type = specified,
                                         .function = false,
                                         .parameters = {}};
            return unspecialized(d, d.template_id().name());
        },
        [&](OperatorTemplateId d) -> Analysed<DeclaratorMeaning> {
            if (reads_template_id(place))
                return DeclaratorMeaning{.id = d,
                                         .type = specified,
                                         .function = false,
                                         .parameters = {}};
            return unspecialized(d, syntax::unqualified_name(d).name);
        },
    });
}

/* [temp.class.spec], [temp.expl.spec]/1: a declarator-id `id` that is a
   template-id of `name` where nothing is specialized (clang's words) */
Failed DeclarationRules::unspecialized(SyntaxElement id, SyntaxElement name)
{
    Optional<Template> of;
    if (auto found = NameLookup(context).unqualified(context.name(name), name);
        found && found->first())
        of = found->first()->as_template();
    if (context.in_template() && of &&
        of->templated() != DeclarationKind::Function)
        return context.not_yet(id, "temp.names", "a template-id");
    if (context.in_template())
        return context.ill_formed(id, "temp.class.spec",
                                  "function template partial specialization is "
                                  "not allowed");
    return context.ill_formed(id, "temp.expl.spec",
                              "template specialization requires 'template<>'");
}

/* [dcl.array]/1: in `T D1 [ constant-expression_opt ]` D1's type is
   "array of N T"; /3: the suffixes of D1 [N][M] apply from the last,
   "array of N array of M T" */
/* [dcl.decl]/4: after a noptr-declarator, `[ ]` suffixes or
   parameters-and-qualifiers; the parse keeps there too the
   attribute-specifier-seq after a declarator-id or an array's `]`, and
   GNU attributes ([ext:gnu_attributes]): checked, then left out of
   `suffixes`; those of an entity whose kind its declaration decides, into
   `entity` (DeclaratorMeaning::attributes) */
static Checked
declarator_suffixes(Context &context,
                    ScratchFrame<syntax::DeclaratorSuffix> &suffixes,
                    SyntaxElement &entity, Optional<AttributeEffects &> effects)
{
    /* [dcl.meaning]/1: "The optional attribute-specifier-seq following a
       declarator-id appertains to the entity that is declared", a
       function when a parameters-and-qualifiers follows; [dcl.array]/3:
       after `]`, "to the array type"; GNU's, to the declaration */
    AttributeSubject subject = AttributeSubject::Declared;
    for (syntax::DeclaratorSuffix suffix : suffixes)
        if (suffix.kind == syntax::DeclaratorSuffix::Kind::Parameters)
            subject = AttributeSubject::Function;
    uint32_t kept = 0;
    for (uint32_t i = 0; i < suffixes.size(); i++) {
        syntax::DeclaratorSuffix suffix = suffixes[i];
        if (suffix.kind == syntax::DeclaratorSuffix::Kind::Array)
            subject = AttributeSubject::Type;
        if (suffix.kind != syntax::DeclaratorSuffix::Kind::Other) {
            suffixes.set(kept++, suffix);
            continue;
        }
        SyntaxElement written = suffix.start;
        if (written.is_token() || !written.is(SyntaxKind::AttributeSpecifierSeq,
                                              SyntaxKind::AttributeSpecifier,
                                              SyntaxKind::GnuAttributeSpecifier,
                                              SyntaxKind::AlignmentSpecifier))
            return context.not_yet(written, "dcl.decl",
                                   "this part of a declarator");
        AttributeSubject here = subject;
        if (written.is(SyntaxKind::GnuAttributeSpecifier))
            here = AttributeSubject::Declared;
        if (here == AttributeSubject::Declared &&
            !written.is(SyntaxKind::GnuAttributeSpecifier)) {
            entity = written;
            continue;
        }
        /* (more than one of GNU's are a seq: each to the declaration) */
        ScratchFrame<SyntaxElement> own(context.scratch);
        if (here == AttributeSubject::Type &&
            written.is(SyntaxKind::AttributeSpecifierSeq))
            syntax::attribute_specifiers(written, &own);
        else
            own.append(written);
        for (SyntaxElement specifier : own) {
            AttributeSubject of = here;
            if (!specifier.is_token() &&
                specifier.is(SyntaxKind::GnuAttributeSpecifier))
                of = AttributeSubject::Declared;
            if (Checked checked = attributes(context, specifier, of, effects);
                !checked)
                return checked;
        }
    }
    suffixes.truncate(kept);
    return done;
}

/* (the name clang's diagnostic of a negative bound gives: `declared`) */
Analysed<Type> DeclarationRules::array_suffixes(
    const ScratchFrame<syntax::DeclaratorSuffix> &suffixes,
    SyntaxElement declared, Type element)
{
    Type type = element;
    Failures failures;
    for (uint32_t i = suffixes.size(); i-- > 0;) {
        syntax::DeclaratorSuffix suffix = suffixes[i];
        /* (no type after a failed suffix: the bounds are written all the
           same) */
        if (failures) {
            if (suffix.bound)
                failures.add(ExpressionRules(context).expression(suffix.bound));
            continue;
        }
        auto array = array_suffix(suffix.start, suffix.bound, type, declared);
        failures.add(array);
        if (array)
            type = *array;
    }
    if (failures)
        return failures.failed();
    return type;
}

/*
 * [dcl.name]/1:
 *
 *     ptr-abstract-declarator:
 *         noptr-abstract-declarator
 *         ptr-operator ptr-abstract-declarator_opt
 *     noptr-abstract-declarator:
 *         noptr-abstract-declarator_opt parameters-and-qualifiers
 *         noptr-abstract-declarator_opt [ constant-expression_opt ] attribute-specifier-seq_opt
 *         ( ptr-abstract-declarator )
 *
 * [dcl.name]/1: "It is possible to identify uniquely the location in the
 * abstract-declarator where the identifier would appear if the
 * construction were a declarator in a declaration": the type is the one
 * that declarator would give it, composed the same way ([dcl.meaning])
 */
Analysed<Type>
DeclarationRules::abstract_declarator(SyntaxElement written, Type specified,
                                      bool composed,
                                      Optional<AttributeEffects &> parameter)
{
    return syntax::PtrAbstractDeclarator(written).visit(Overloaded{
        [&](syntax::PtrAbstractDeclarator d) -> Analysed<Type> {
            /* [dcl.name]/1: an abstract-pack-declarator, `&...`; that it is
               a pack is the parameter-declaration's to know */
            if (SyntaxElement packed = syntax::abstract_pack_operator(d))
                return abstract_declarator(packed, specified, composed,
                                           parameter);
            return context.not_yet(d, "dcl.name", "this abstract-declarator");
        },
        [&](syntax::PtrOperator op) -> Analysed<Type> {
            return ptr_operator(op, specified, composed, none_value, parameter);
        },
        [&](syntax::PointerAbstractDeclarator d) -> Analysed<Type> {
            auto made =
                ptr_operator(syntax::abstract_ptr_operator(d), specified,
                             composed, none_value, parameter);
            if (!made)
                return made.failure();
            if (SyntaxElement inner = syntax::abstract_inner(d))
                return abstract_declarator(inner, *made, true, parameter);
            return *made;
        },
        [&](syntax::NoptrAbstractDeclarator d) -> Analysed<Type> {
            SyntaxElement inner = syntax::abstract_parenthesized(d);
            ScratchFrame<syntax::DeclaratorSuffix> suffixes(context.scratch);
            syntax::abstract_declarator_suffixes(d, &suffixes);
            /* (no declarator-id: what follows none appertains to the
               type) */
            SyntaxElement entity;
            if (Checked known = declarator_suffixes(context, suffixes, entity);
                !known)
                return known.failure();
            if (Checked known =
                    attributes(context, entity, AttributeSubject::Type);
                !known)
                return known.failure();
            if (d.parameters_and_qualifiers()) {
                /* [dcl.fct]/1 as a type-id, `int (int)`, or around another
                   abstract-declarator, `int (*)(int)`; with array
                   suffixes, refused */
                if (suffixes.size() != 1)
                    return context.not_yet(d, "dcl.fct",
                                           "an abstract declarator of a "
                                           "function and an array");
                /* [dcl.fct]/11 */
                if (specified.as_array())
                    return context.ill_formed(d, "dcl.fct",
                                              "a function returning an array");
                if (specified.as_function_type())
                    return context.ill_formed(
                        d, "dcl.fct", "a function returning a function");
                auto parameters = parameters_and_qualifiers(
                    d.parameters_and_qualifiers(), false);
                if (!parameters)
                    return parameters.failure();
                auto function = function_type(d, specified, *parameters);
                context.drop_parameters(*parameters);
                /* `int (*)(int)`: the inner one's type made of it */
                if (function && inner)
                    return abstract_declarator(inner, *function, true,
                                               parameter);
                return function;
            }
            auto array = array_suffixes(
                suffixes, syntax::declarator_id(SyntaxElement(d)), specified);
            if (!array)
                return array.failure();
            if (inner)
                return abstract_declarator(inner, *array, true, parameter);
            return *array;
        },
    });
}

/* [dcl.array]/1: "array of N T" (or /4, of unknown bound) */
/* [dcl.array]/1: what no array is made of */
Checked DeclarationRules::array_element(SyntaxElement bracket, Type element)
{
    /* [dcl.array]/1: "T is called the array element type; this type shall
       not be a placeholder type, a reference type, a function type, an
       array of unknown bound, or cv void" */
    if (Checked checked = no_deduced_class(bracket, element, "array of");
        !checked)
        return checked.failure();
    if (element.is_decltype_auto())
        return context.ill_formed(bracket, "dcl.spec.auto",
                                  "cannot form array of 'decltype(auto)'");
    if (element.as_reference())
        return context.ill_formed(bracket, "dcl.array",
                                  "an array of references");
    if (element.is_void())
        return context.ill_formed(bracket, "dcl.array", "an array of void");
    if (element.as_function_type())
        return context.ill_formed(bracket, "dcl.array",
                                  "an array of functions");
    if (element.is_sizeless())
        return context.ill_formed(bracket, "impl.clang",
                                  "array has sizeless element type '{}'",
                                  element);
    if (element.is_array_of_unknown_bound())
        return context.ill_formed(bracket, "dcl.array",
                                  "an array of arrays of unknown bound");
    return done;
}

Analysed<Type> DeclarationRules::array_suffix(SyntaxElement bracket,
                                              SyntaxElement bound, Type element,
                                              SyntaxElement declared)
{
    if (Checked checked = array_element(bracket, element); !checked) {
        /* the bound is written all the same */
        if (bound)
            return worse(checked.failure(),
                         ExpressionRules(context).expression(bound));
        return checked.failure();
    }
    /* [class.abstract]/2: no object of an abstract class is an element */
    SyntaxElement at = bracket;
    if (declared)
        at = declared;
    if (Checked checked = not_abstract(context, context.location(at), element,
                                       AbstractUse::ArrayElement);
        !checked)
        return checked.failure();
    if (!bound)
        return context.array_of(element, Optional<uint64_t>());
    /* [dcl.array]/1: N is "a converted constant expression of type
       std::size_t ([expr.const])" whose value is greater than zero */
    ExpressionRules expressions(context);
    auto value = expressions.expression(bound);
    if (!value)
        return value.failure();
    /* [temp.dep.type]/7.8: a value-dependent bound, known at
       instantiation (one that names a pack is not, but its expansion is) */
    bool packed = has_unexpanded_pack(context, *value);
    if (value->is_value_dependent() || packed) {
        Type made = context.dependent_array_of(element, *value);
        /* [ext:clang_vla]: in a function, a variable length array if the
           substituted bound is no constant */
        ScopeKind kind = context.scope().kind();
        if (!packed && kind != ScopeKind::Class &&
            kind != ScopeKind::Namespace &&
            kind != ScopeKind::TemplateParameters) {
            /* (where no one takes the bound, not yet analysed) */
            if (context.vla.collecting)
                context.vla.written.append(made);
            else
                context.vla.refused.append(value->index());
        }
        return made;
    }
    /* [expr.const]/10: of an integral type, converted by integral
       promotions and conversions "other than narrowing conversions"
       ([dcl.init.list]/7.4: a negative value to an unsigned type is one);
       of a class, what its conversion function yields */
    if (value->type().as_class()) {
        value = InitializationRules(context).conversion_result(
            Type::fundamental(context.size_type()), *value);
        if (!value)
            return value.failure();
    }
    Type read = value->type().loaded_type();
    if (!read.is_integral() && !read.is_unscoped_enumeration()) {
        if (!declared)
            return context.ill_formed(bound, "dcl.array",
                                      "array size is not an integral constant "
                                      "expression");
        return context.ill_formed(bound, "dcl.array",
                                  "size of array has non-integer type '{}'",
                                  value->type());
    }
    Expression prvalue = *value;
    auto constant = InitializationRules(context).promoted_value(prvalue);
    if (!constant)
        return constant.failure();
    if (!*constant)
        return variable_length_array(context, bound, prvalue, element,
                                     declared);
    common::Int128 asked =
        context.integer_of(**constant, prvalue.type().representation());
    /* [impl.clang]
       "'a' declared as an array with a negative size", or of an abstract
       declarator "array size is negative" */
    if (context.is_signed(prvalue.type().representation()) && asked < 0) {
        if (!declared)
            return context.ill_formed(bound, "dcl.array",
                                      "array size is negative");
        return context.ill_formed(bound, "dcl.array",
                                  "'{}' declared as an array with a negative "
                                  "size",
                                  context.name(declared));
    }
    /* [ext:gnu_zero_length_array]: an array of no elements, of no bytes */
    auto n = static_cast<common::UInt128>(asked);
    if (!context.array_fits(element, n))
        return context.ill_formed(bound, "dcl.array",
                                  "array is too large ({} elements)",
                                  GroupedInteger{asked});
    return context.array_of(element,
                            Optional<uint64_t>(static_cast<uint64_t>(n)));
}

/*
 * [dcl.decl]/4:
 *
 *     ptr-operator:
 *         * attribute-specifier-seq_opt cv-qualifier-seq_opt
 *         & attribute-specifier-seq_opt
 *         && attribute-specifier-seq_opt
 *         nested-name-specifier * attribute-specifier-seq_opt cv-qualifier-seq_opt
 *
 * the type of D1 in `T ptr-operator D1`: [dcl.ptr]/1 "cv pointer to T",
 * [dcl.ref]/1 "reference to T"
 */
Analysed<Type>
DeclarationRules::ptr_operator(syntax::PtrOperator written, Type operand,
                               bool composed,
                               Optional<AttributeEffects &> declared,
                               Optional<AttributeEffects &> parameter)
{
    /* OPTIMIZATION: `*` alone, of a type that any pointer may point to */
    if (written.has(SyntaxFact::Plain) &&
        (operand.as_pointer() || operand.as_class() ||
         (operand.fundamental_type() != FundamentalType::None &&
          !operand.is_externref()))) {
        if (parameter)
            parameter->nonnull_pointer = false;
        return context.pointer_to(operand);
    }
    /* [dcl.ptr]/1, [dcl.ref]/1: "The optional attribute-specifier-seq
       appertains to the pointer and not to the object pointed to" */
    AttributeEffects of_pointer;
    of_pointer.sizes_only = true;
    of_pointer.passes_declared = declared.has_value();
    Optional<AttributeEffects &> taking;
    if (parameter || declared ||
        makes_type(context, written.attribute_specifier_seq()))
        taking = of_pointer;
    if (Checked checked = attributes(context, written.attribute_specifier_seq(),
                                     AttributeSubject::Type, taking);
        !checked)
        return checked.failure();
    if ((of_pointer.object_size || of_pointer.nonnull) && parameter)
        parameter->merge(of_pointer);
    if (parameter)
        parameter->nonnull_pointer = false;
    /* [ext:gnu_attributes]: `void *__attribute__((target("x"))) f()` asks
       it of f, `T *__attribute__((cleanup(f))) v` of v, as clang */
    if (declared) {
        declared->symbol.merge(of_pointer.symbol);
        if (of_pointer.cleanup)
            declared->cleanup = of_pointer.cleanup;
        if (of_pointer.cleanup || !of_pointer.symbol.asks_nothing())
            declared->at = of_pointer.at;
    }
    AttributeEffects::AddressSpace space = of_pointer.take_space();
    bool block =
        syntax::ptr_operator_token(written).is(PreprocessingOpOrPunc::Caret);
    if (block) {
        /* [ext:clang_blocks] "a block pointer to function type" */
        if (!context.blocks_enabled())
            return context.ill_formed(written, "ext:clang_blocks",
                                      "blocks support disabled - compile with "
                                      "-fblocks or pick a deployment target "
                                      "that supports them");
        if (operand.is_dependent())
            return context.not_yet(written, "ext:clang_blocks",
                                   "a dependent block pointer");
        if (!operand.as_function_type())
            return context.ill_formed(written, "ext:clang_blocks",
                                      "block pointer to non-function type is "
                                      "invalid");
    }
    /* [dcl.ref]/5: "There shall be no references to references, ... and
       no pointers to references" (/6: but a reference a typedef-name
       denotes collapses) */
    NestedNameSpecifier of_class = written.nested_name_specifier();
    bool reference =
        !block && !of_class &&
        !syntax::ptr_operator_token(written).is(PreprocessingOpOrPunc::Star);
    const char *formed = "pointer to";
    if (reference)
        formed = "reference to";
    if (Checked checked = no_deduced_class(written, operand, formed); !checked)
        return checked.failure();
    /* [dcl.type.auto.deduct]/5: "If the placeholder is the decltype(auto)
       type-specifier, T shall be the placeholder alone." */
    if (operand.is_decltype_auto())
        return context.ill_formed(written, "dcl.type.auto.deduct",
                                  "cannot form {} 'decltype(auto)'", formed);
    if (operand.as_reference()) {
        if (!reference)
            return context.ill_formed(written, "dcl.ref",
                                      "a pointer to a reference");
        /* (only through parentheses, `int &(&r)`: the parse rejects the
           rest; [impl.] clang accepts that one and GCC rejects it) */
        if (composed)
            return context.not_yet(written, "dcl.ref",
                                   "a reference to a reference written "
                                   "around parentheses");
    }
    if (operand.is_externref())
        return context.ill_formed(written, "impl.clang",
                                  "{} WebAssembly reference type is not "
                                  "allowed",
                                  formed);
    /* [dcl.fct]/6: "the function type to which a pointer to member
       refers" may have a cv-qualifier-seq or a ref-qualifier */
    Optional<Type> pointer;
    if (of_class) {
        auto made = member_pointer(context, written, of_class, operand);
        if (!made)
            return made.failure();
        pointer = *made;
    }
    const char *what = "pointer to function type";
    if (reference)
        what = "reference to function type";
    if (!of_class)
        if (Checked checked =
                unqualified_function(SyntaxElement(written), operand, what);
            !checked)
            return checked.failure();
    ScratchFrame<SyntaxElement> qualifiers(context.scratch);
    syntax::ptr_operator_qualifiers(written, &qualifiers);
    if (reference) {
        for (SyntaxElement qualifier : qualifiers)
            if (qualifier.extension_keyword() == ExtensionKeyword::Atomic)
                return context.ill_formed(qualifier, "ext:clang_atomic",
                                          "'_Atomic' qualifier may not be "
                                          "applied to a reference");
        for (SyntaxElement qualifier : qualifiers) {
            if (!is_convention_or_nullability(qualifier))
                continue;
            auto convention = calling_convention(context, qualifier);
            if (!convention)
                return convention.failure();
            if (!*convention)
                return context.ill_formed(qualifier, "ext:clang_nullability",
                                          "nullability specifier cannot be "
                                          "applied to a reference");
        }
        /* [dcl.ref]/1: "A declarator that specifies the type 'reference
           to cv void' is ill-formed." */
        if (operand.is_void())
            return context.ill_formed(written, "dcl.ref",
                                      "a reference to void");
        if (space.at)
            return context.not_yet(space.at, "ext:clang_address_space",
                                   "an address space of a reference");
        return context.reference_to(operand,
                                    syntax::ptr_operator_token(written).is(
                                        PreprocessingOpOrPunc::Ampersand));
    }
    /* [ext:microsoft_calling_convention]: a pointer of 4 bytes */
    if (of_pointer.narrow) {
        if (block || of_class || operand.is_placeholder() ||
            operand.as_function_type() ||
            operand.element_type().qualifiers().space)
            return context.not_yet(written, "ext:microsoft_calling_convention",
                                   "a __ptr32 pointer to this type");
        operand = context.of_narrow_pointer(operand);
        if (parameter)
            parameter->narrow = true;
    }
    if (block)
        pointer = context.block_pointer_to(operand);
    else if (!of_class)
        pointer = context.pointer_to(operand);
    CvQualifiers cv;
    /* [ext:clang_atomic]: T *_Atomic is _Atomic(T *), the other
       qualifiers the atomic type's */
    SyntaxElement atomic;
    Nullability nullability(context);
    for (SyntaxElement qualifier : qualifiers) {
        /* [dcl.decl]/5: "the cv-qualifier-seq" of a ptr-operator; one
           written twice is the same qualifier (clang: a warning, which
           sema has none of) */
        if (qualifier.is(StandardKeyword::Const))
            cv.const_ = true;
        else if (qualifier.is(StandardKeyword::Volatile))
            cv.volatile_ = true;
        /* [ext:gnu_restrict]: __restrict is part of the type (`int
           *__restrict` is not `int *`) */
        else if (qualifier.extension_keyword() == ExtensionKeyword::Restrict)
            cv.restrict_ = true;
        else if (qualifier.extension_keyword() == ExtensionKeyword::Atomic)
            atomic = qualifier;
        else if (qualifier.extension_keyword() == ExtensionKeyword::Unaligned)
            cv.unaligned_ = true;
        else if (qualifier.is(SyntaxKind::ClangPtrauthQualifier))
            ptrauth_qualifier(qualifier, *pointer);
        /* [ext:clang_nullability]: a pointer can always have one */
        else if (is_convention_or_nullability(qualifier)) {
            auto convention = calling_convention(context, qualifier);
            if (!convention)
                return convention.failure();
            if (!*convention)
                if (Checked added = nullability.add(qualifier); !added)
                    return added.failure();
        } else
            return context.not_yet(qualifier, "dcl.ptr",
                                   "a qualifier of a pointer other than "
                                   "const and volatile");
    }
    if (parameter)
        parameter->nonnull_pointer = nullability.nonnull();
    if (!atomic)
        return in_address_space(context, space, pointer->qualified(cv));
    auto made = atomic_type(atomic, *pointer);
    if (!made)
        return made;
    return in_address_space(context, space, made->qualified(cv));
}

/* [dcl.mptr]/1: "pointer to member of class nested-name-specifier of type
   T", its cv-qualifiers apart */
static Analysed<Type> member_pointer(Context &context,
                                     syntax::PtrOperator written,
                                     NestedNameSpecifier of_class, Type member)
{
    /* (GNU's placement for the pointer's class is a syntax error clang
       reports: "'N' does not point into a class") */
    /* (the class need not be complete, [dcl.mptr]) */
    auto named =
        qualifier(context, of_class, false, none_value, none_value, false);
    if (!named)
        return named.failure();
    Optional<Type> class_ = named->dependent;
    if (class_) {
        class_ = class_->unqualified();
    } else {
        Optional<Class> c;
        if (auto owner = named->region->owner())
            c = owner->as_class();
        if (!c)
            return context.ill_formed(written, "dcl.mptr",
                                      "the nested-name-specifier of a pointer "
                                      "to member does not name a class");
        /* (the size of the pointer depends on the class's bases: a
           specialization is made, and an incomplete class is of the most
           general form) */
        if (context.microsoft_layout())
            if (Checked made = TemplateRules(context).complete(*c); !made)
                return made.failure();
        class_ = Type::of_class(*c);
    }
    /* /3: "A pointer to member shall not point to a static member of a
       class ([class.static]), a member with reference type, or “cv
       void”." */
    if (member.as_reference())
        return context.ill_formed(written, "dcl.mptr",
                                  "a pointer to member of reference type "
                                  "'{}'",
                                  member);
    if (member.is_void())
        return context.ill_formed(written, "dcl.mptr",
                                  "a pointer to member of type void");
    return context.member_pointer_to(*class_, member);
}

/* [dcl.fct]/6: "A function type with a cv-qualifier-seq or a ref-qualifier
   (including a type named by typedef-name ([dcl.typedef], [temp.param]))
   shall appear only as: the function type for a non-static member function,
   the function type to which a pointer to member refers, the top-level
   function type of a function typedef declaration or alias-declaration, the
   type-id in the default argument of a type-parameter, or the type-id of a
   template-argument for a type-parameter": not where a declaration,
   `what`, is of `type` */
Checked DeclarationRules::unqualified_function(SyntaxElement at, Type type,
                                               const char *what)
{
    auto function = type.as_function_type();
    if (!function || !function->qualifiers().of_object())
        return done;
    return context.ill_formed(at, "dcl.fct",
                              "{} '{}' cannot have '{}' qualifier", what, type,
                              function->qualifiers());
}

/* where a parameters-and-qualifiers has its cv-qualifier-seq, or without
   one its ref-qualifier ({}: neither) */
static SyntaxElement object_qualifiers(syntax::ParametersAndQualifiers written)
{
    if (SyntaxElement cv = syntax::cv_qualifier_seq(written))
        return cv;
    return syntax::ref_qualifier(written);
}

/* [ext:microsoft_declspec] (-fms-extensions): a member declared in its class with
   the class's own name before it ("extra qualification"): the name without
   it ({}: not that) */
SyntaxElement DeclarationRules::extra_qualification(QualifiedId written)
{
    if (!context.microsoft_extensions() || !context.scope().owner())
        return {};
    Scope here = context.scope().outside_template_parameters();
    if (here.kind() != ScopeKind::Class)
        return {};
    SyntaxElement identifier = written.identifier();
    if (DestructorTypeId destructor = syntax::destructor_declarator_id(written))
        identifier = destructor;
    if (OperatorFunctionId op = syntax::operator_declarator_id(written))
        identifier = op;
    auto region =
        nested_name_specifier(context, written.nested_name_specifier(), true);
    if (!region || region->kind() != QualifiedRegion::Kind::Class ||
        !(*region->members().owner() == *here.owner()))
        return {};
    return identifier;
}

/* [impl.clang]: a namespace's member declared in it with the namespace named
   before it, in clang's words */
void DeclarationRules::qualified_in_own_namespace(SyntaxElement name,
                                                  Scope named)
{
    Scope here = context.scope().outside_template_parameters();
    if (here.kind() == ScopeKind::Namespace && named == here)
        context.warning(context.location(name), "extra-qualification",
                        "extra qualification on member '{}'",
                        context.name(name));
}

/* [dcl.meaning]/1: a member declared in its class by a qualified name (clang's
   words) */
Failed DeclarationRules::qualified_member(QualifiedId written)
{
    const char *tilde = "";
    SyntaxElement name = written.identifier();
    if (DestructorTypeId destructor =
            syntax::destructor_declarator_id(written)) {
        tilde = "~";
        name = syntax::destroyed_name(destructor);
    } else if (!name) {
        name = syntax::unqualified_name(written.unqualified_id()).name;
    }
    if (!name || !name.is_identifier())
        return context.ill_formed(
            written, "dcl.meaning",
            "a class member cannot have a qualified name");
    auto region =
        nested_name_specifier(context, written.nested_name_specifier(), true);
    if (!region)
        return region.failure();
    Scope here = context.scope().outside_template_parameters();
    if (region->kind() == QualifiedRegion::Kind::Class &&
        *region->members().owner() == *here.owner())
        return context.ill_formed(written, "dcl.meaning",
                                  "extra qualification on member '{}{}'", tilde,
                                  context.name(name));
    return context.ill_formed(written, "dcl.meaning",
                              "non-friend class member '{}{}' cannot have a "
                              "qualified name",
                              tilde, context.name(name));
}

bool DeclarationRules::declares_function(SyntaxElement d1,
                                         DeclaratorPlace place)
{
    if (!place.qualified && !d1.is_token() && QualifiedId::accepts(d1.kind()))
        if (SyntaxElement own = extra_qualification(QualifiedId(d1)))
            d1 = own;
    if (place.qualified && !d1.is_token() && QualifiedId::accepts(d1.kind())) {
        if (SyntaxElement id = syntax::template_declarator_id(d1);
            id && reads_template_id(place))
            return true;
        if (QualifiedId(d1).identifier())
            d1 = QualifiedId(d1).identifier();
    }
    return d1.is_identifier() || syntax::destructor_declarator_id(d1) ||
           syntax::operator_declarator_id(d1) ||
           syntax::conversion_declarator_id(d1) ||
           (reads_template_id(place) && syntax::is_template_id(d1));
}

Analysed<Type> DeclarationRules::function_type(SyntaxElement at, Type returns,
                                               FunctionParameters parameters)
{
    ExceptionState state = context.parameter_list(parameters).exception_state();
    if (state != ExceptionState::Known && state != ExceptionState::Dependent)
        return context.not_yet(at, "except.spec",
                               "a value-dependent exception specification of "
                               "a function type");
    /* [dcl.fct.default]/3: "A default argument shall be specified only in
       the parameter-declaration-clause of a function declaration" (clang's
       words) */
    Optional<Location> defaulted;
    for (Parameter parameter : context.parameter_list(parameters))
        if (parameter.has_default && !defaulted)
            defaulted = parameter.where;
    if (defaulted)
        return context.ill_formed(*defaulted, "dcl.fct.default",
                                  "default arguments can only be specified "
                                  "for parameters in a function declaration");
    return context.function_type(returns, parameters);
}

Optional<Type>
DeclarationRules::declarator_object(const FunctionParameters &list,
                                    DeclaratorPlace place)
{
    if (place.of != DeclaratorOf::NonStaticMember && !place.qualified)
        return none_value;
    /* (a friend's is a member of another class, if of any) */
    if (context.friend_declarator || place.of == DeclaratorOf::Friend)
        return none_value;
    Optional<Scope> around = context.scope();
    while (around && around->is_template_parameters())
        around = around->enclosing();
    if (!around || !around->owner())
        return none_value;
    auto in = around->owner()->as_class();
    if (!in)
        return none_value;
    return Type::of_class(*in).qualified(list.object_cv);
}

bool is_convention_or_nullability(SyntaxElement keyword)
{
    return keyword.extension_keyword() == ExtensionKeyword::Nullability ||
           keyword.extension_keyword() == ExtensionKeyword::CallingConvention;
}

/* [ext:microsoft_calling_convention]: `keyword` among the specifiers or
   the qualifiers of a pointer, true when it names a calling convention or a
   pointer's size.  One the target has no other of is checked away as clang
   does (a warning where it is not Windows'); one that changes the call or
   the pointer is not lowered yet */
Analysed<bool> calling_convention(Context &context, SyntaxElement keyword)
{
    enum class Effect : uint8_t {
        None,
        /* ignored, with a warning off Windows */
        Ignored,
        /* another way of calling on x86-64, ignored elsewhere */
        X64,
        /* a 32-bit pointer */
        Narrow,
    };
    struct Spelling {
        const char *name;
        Effect effect;
    };
    static constexpr auto spellings = std::to_array<Spelling>({
        {.name = "__cdecl", .effect = Effect::None},
        {.name = "_cdecl", .effect = Effect::None},
        {.name = "__ptr64", .effect = Effect::None},
        {.name = "__sptr", .effect = Effect::None},
        {.name = "__uptr", .effect = Effect::None},
        {.name = "__stdcall", .effect = Effect::Ignored},
        {.name = "_stdcall", .effect = Effect::Ignored},
        {.name = "__fastcall", .effect = Effect::Ignored},
        {.name = "_fastcall", .effect = Effect::Ignored},
        {.name = "__thiscall", .effect = Effect::Ignored},
        {.name = "_thiscall", .effect = Effect::Ignored},
        {.name = "__pascal", .effect = Effect::Ignored},
        {.name = "__vectorcall", .effect = Effect::X64},
        {.name = "_vectorcall", .effect = Effect::X64},
        {.name = "__regcall", .effect = Effect::X64},
        {.name = "__ptr32", .effect = Effect::Narrow},
    });
    for (Spelling spelling : spellings) {
        if (!context.spells(keyword, spelling.name))
            continue;
        if (spelling.effect == Effect::Narrow ||
            (spelling.effect == Effect::X64 && context.is_x86_64()))
            return context.not_yet(keyword, "ext:microsoft_calling_convention",
                                   "this calling convention or pointer size");
        if (spelling.effect != Effect::None && !context.is_windows())
            context.warning(context.location(keyword), "ignored-attributes",
                            "'{}' calling convention is not supported for "
                            "this target",
                            spelling.name);
        return true;
    }
    return false;
}

/* D1 ( parameter-declaration-clause ) ..., `whole`, declaring a function
   of parameters `parameters` returning `specified` */
Analysed<DeclaratorMeaning> DeclarationRules::declared_function(
    SyntaxElement whole, SyntaxElement d1,
    syntax::ParametersAndQualifiers written_parameters, Type specified,
    FunctionParameters parameters, DeclaratorPlace place)
{
    /* [dcl.fct]/1: D1 another declarator, `(*p)(int)`: its type is
       "function of (parameter-type-list) returning T", the names
       of the parameters gone with the declarator's scope
       ([basic.scope.param]) */
    SyntaxElement id = d1;
    /* (a qualified declarator-id names the function too: its
       nested-name-specifier is declarator_qualifier's) */
    if (place.qualified && !d1.is_token() && QualifiedId::accepts(d1.kind())) {
        id = QualifiedId(d1).identifier();
        if (reads_template_id(place) && !id)
            id = syntax::template_declarator_id(d1);
    } else if (!d1.is_token() && QualifiedId::accepts(d1.kind())) {
        if (SyntaxElement own = extra_qualification(QualifiedId(d1))) {
            id = own;
        } else if (context.scope().outside_template_parameters().kind() ==
                   ScopeKind::Class) {
            context.drop_parameters(parameters);
            return qualified_member(QualifiedId(d1));
        }
    }
    /* [class.dtor]/1: ~ class-name names a destructor */
    if (DestructorTypeId destructor = syntax::destructor_declarator_id(d1))
        id = destructor;
    /* [over.oper]/1: operator @ names an operator function */
    if (OperatorFunctionId op = syntax::operator_declarator_id(d1)) {
        auto allocation = syntax::allocation_function_words(op);
        /* [except.spec]/10: "A deallocation function
           ([basic.stc.dynamic.deallocation]) with no explicit
           noexcept-specifier has a non-throwing exception
           specification." */
        if (allocation && allocation->delete_ && !parameters.noexcept_written)
            parameters.non_throwing = true;
        if (!allocation && !syntax::operator_function_operator(op))
            return context.not_yet(op, "over.oper", "this operator function");
        id = op;
    }
    if (LiteralOperatorId literal = syntax::literal_declarator_id(d1))
        id = literal;
    if (ConversionFunctionId conversion =
            syntax::conversion_declarator_id(d1)) {
        auto type = ConversionFunctionRules(*this).conversion_type(conversion);
        if (type)
            type = ConversionFunctionRules(*this).conversion_function(
                conversion, *type, parameters, place.qualified);
        if (!type) {
            context.drop_parameters(parameters);
            return type.failure();
        }
        id = conversion;
        specified = *type;
    }
    /* [impl.clang]: S<T>(...) in the class template's definition declares a
       constructor, as before C++20 ([class.ctor]/1 now has the
       injected-class-name alone) */
    if (id && !place.qualified && !reads_template_id(place) &&
        SyntaxRef(whole).has(SyntaxFact::Constructor) &&
        syntax::is_template_id(id))
        id = syntax::unqualified_name(id).name;
    /* [diff.cpp03.class]/2: before C++11 a destructor without an exception
       specification may throw anything, as any other function: as if
       noexcept(false) were written */
    if (id && syntax::destructor_declarator_id(id) &&
        !context.has(
            LanguageFeature::DestructorsWithImplicitExceptionSpecification))
        parameters.noexcept_written = true;
    bool template_id =
        reads_template_id(place) && id && syntax::is_template_id(id);
    if (!id || (!id.is_identifier() && !syntax::destructor_declarator_id(id) &&
                !syntax::operator_declarator_id(id) &&
                !syntax::conversion_declarator_id(id) &&
                !syntax::literal_declarator_id(id) && !template_id)) {
        auto function = function_type(whole, specified, parameters);
        context.drop_parameters(parameters);
        if (!function)
            return function.failure();
        return composed_declarator(d1, *function, true, place);
    }
    return DeclaratorMeaning{.id = id,
                             .type = specified,
                             .function = true,
                             .parameters = parameters,
                             .object_cv_written =
                                 object_qualifiers(written_parameters)};
}

/* [dcl.fct]/2: "D1 ( parameter-declaration-clause ) cv-qualifier-seq_opt
   ref-qualifier_opt noexcept-specifier_opt attribute-specifier-seq_opt
   trailing-return-type", the decl-specifier-seq auto alone; the function
   returns the trailing-return-type's type */
Analysed<DeclaratorMeaning>
DeclarationRules::trailing_return_declarator(TrailingReturnDeclarator written,
                                             Type specified, bool composed,
                                             DeclaratorPlace place)
{
    if (composed || specified.qualifiers().any())
        return context.ill_formed(written, "dcl.fct",
                                  "a function with a trailing-return-type "
                                  "whose decl-specifier-seq is not auto");
    SyntaxElement inner = syntax::declarator_before_trailing_return(written);
    if (inner.is_token() || !SuffixedDeclarator::accepts(inner.kind()) ||
        !SuffixedDeclarator(inner).parameters_and_qualifiers()) {
        const char *expected = "expected ';' after top level declarator";
        if (syntax::declared_parameters(inner))
            expected = "expected function body after function declarator";
        return context.ill_formed(written, "dcl.fct", "{}", expected);
    }
    SuffixedDeclarator function(inner);
    ScratchFrame<syntax::DeclaratorSuffix> suffixes(context.scratch);
    syntax::declarator_suffixes(function, &suffixes);
    /* (of a function: none left to the declaration) */
    SyntaxElement entity;
    AttributeEffects effects;
    if (Checked known = declarator_suffixes(context, suffixes, entity, effects);
        !known)
        return known.failure();
    if (Checked known = gnu_declarator(context, written, effects); !known)
        return known.failure();
    if (suffixes.size() != 1)
        return context.not_yet(written, "dcl.fct",
                               "a trailing-return-type of a declarator other "
                               "than a function's");
    SyntaxElement d1 = syntax::declarator_before_parameters(function);
    /* [class.conv.fct]/1: "The type of the conversion function ([dcl.fct]) is
       "function taking no parameter returning conversion-type-id"."
       (reported; the function is declared all the same, [impl.clang]) */
    bool conversion = static_cast<bool>(syntax::conversion_declarator_id(d1));
    if (conversion)
        context.ill_formed(written.trailing_return_type(), "class.conv.fct",
                           "cannot specify any part of a return type in the "
                           "declaration of a conversion function; put the "
                           "complete type after 'operator'");
    auto parameters =
        parameters_and_qualifiers(function.parameters_and_qualifiers(),
                                  declares_function(d1, place), place, effects);
    if (!parameters)
        return parameters.failure();
    /* [basic.scope.param]/1, [expr.prim.this]/2: the type may name a
       parameter and `this` */
    auto returns = [&] {
        DeclaratorScope in(
            context, *context.parameter_list(*parameters).declarator_scope(),
            declarator_object(*parameters, place));
        Restore<bool> implied(context.typename_implied, true);
        AliasAlignment alias;
        auto named =
            type_id(written.trailing_return_type().type_id(), true, alias);
        if (named && alias)
            context.carry_alignment(*named, Context::Carried::Result);
        return named;
    }();
    if (!returns) {
        context.drop_parameters(*parameters);
        return returns.failure();
    }
    if (returns->as_array() || returns->as_function_type()) {
        context.drop_parameters(*parameters);
        /* [dcl.fct]/11 */
        if (returns->as_array())
            return context.ill_formed(written.trailing_return_type(), "dcl.fct",
                                      "a function returning an array");
        return context.ill_formed(written.trailing_return_type(), "dcl.fct",
                                  "a function returning a function");
    }
    if (half_by_value(context, *returns)) {
        context.drop_parameters(*parameters);
        return context.ill_formed(written.trailing_return_type(),
                                  "ext:clang_float16",
                                  "function return value cannot have __fp16 "
                                  "type; did you forget * ?");
    }
    FunctionParameters with_return = *parameters;
    with_return.trailing_return = true;
    auto meaning =
        declared_function(written, d1, function.parameters_and_qualifiers(),
                          *returns, with_return, place);
    if (!meaning)
        return meaning;
    DeclaratorMeaning &trailing = meaning.in_place();
    trailing.trailing_return = !conversion;
    if (conversion)
        trailing.conversion_return = *returns;
    trailing.names_constructor =
        SyntaxRef(function).has(SyntaxFact::Constructor);
    trailing.effects.merge(effects);
    return meaning;
}

/* [dcl.fct]/2: a trailing-return-type with auto alone; [dcl.spec.auto]/3:
   a function's placeholder return type, deduced from its return
   statements */
Checked DeclarationRules::return_placeholder(const DeclSpecifiers &specifiers,
                                             const DeclaratorMeaning &meaning)
{
    if (!specifiers.placeholder && !meaning.trailing_return)
        return done;
    if (specifiers.placeholder &&
        !(meaning.trailing_return && specifiers.type_constraint))
        return done;
    if (meaning.function)
        context.drop_parameters(meaning.parameters);
    return context.ill_formed(meaning.id, "dcl.fct",
                              "a function with a trailing-return-type "
                              "whose decl-specifier-seq is not auto");
}

/* [dcl.spec.auto]/14: "A function declared with a return type that uses a
   placeholder type shall not be virtual ([class.virtual])." */
Checked
DeclarationRules::placeholder_of_virtual(const DeclSpecifiers &specifiers,
                                         const DeclaratorMeaning &meaning)
{
    if (!specifiers.virtual_ || !meaning.type.has_placeholder())
        return done;
    return context.ill_formed(specifiers.placeholder, "dcl.spec.auto",
                              "function with deduced return type cannot be "
                              "virtual");
}

/*
 * [dcl.fct]/3:
 *
 *     parameter-declaration-clause:
 *         parameter-declaration-list_opt ..._opt
 *         parameter-declaration-list , ...
 *     parameter-declaration-list:
 *         parameter-declaration
 *         parameter-declaration-list , parameter-declaration
 *
 * the parameters, added to the storage's list; [dcl.fct]/4: "If the
 * parameter-declaration-clause is empty, the function takes no arguments."
 */
Analysed<FunctionParameters> DeclarationRules::parameters_and_qualifiers(
    syntax::ParametersAndQualifiers written, bool declares,
    DeclaratorPlace place, Optional<AttributeEffects &> effects)
{
    /* [basic.scope.param]/1: the names "from [their] point of declaration
       ... to the end of the" declarator, or of the function's definition
       (whose body has its own, instantiate_body and function_body) */
    Scope region = context.parameter_region();
    FunctionParameters list = context.parameters_start();
    {
        EnteredScope in(context, region);
        auto clause = parameter_clause(SyntaxRef(written), list, place);
        if (!clause)
            return clause.failure();
        list = *clause;
    }
    list.scope = region.index();
    /* [dcl.fct]/1: the cv-qualifier-seq is part of the function type;
       whether a function may have one is the declaration's ([dcl.fct]/6) */
    CvQualifiers object_cv;
    {
        ScratchFrame<SyntaxElement> qualifiers(context.scratch);
        syntax::cv_qualifiers(written, &qualifiers);
        for (SyntaxElement qualifier : qualifiers) {
            if (qualifier.is(StandardKeyword::Const))
                object_cv.const_ = true;
            else if (qualifier.is(StandardKeyword::Volatile))
                object_cv.volatile_ = true;
            else if (qualifier.extension_keyword() ==
                     ExtensionKeyword::Unaligned)
                object_cv.unaligned_ = true;
            else if (qualifier.extension_keyword() == ExtensionKeyword::Atomic)
                return context.ill_formed(qualifier, "ext:clang_atomic",
                                          "_Atomic is no cv-qualifier of a "
                                          "function type");
            else
                return context.not_yet(qualifier, "dcl.fct",
                                       "a qualifier of a function other "
                                       "than const and volatile");
        }
    }
    RefQualifier object_ref = RefQualifier::None;
    if (SyntaxElement ref = syntax::ref_qualifier(written)) {
        object_ref = RefQualifier::Rvalue;
        if (ref.is(PreprocessingOpOrPunc::Ampersand))
            object_ref = RefQualifier::Lvalue;
    }
    /* [dcl.fct]/1: "The optional attribute-specifier-seq appertains to
       the function type" */
    /* (GNU's there, to the declaration) */
    ScratchFrame<SyntaxElement> own(context.scratch);
    syntax::attribute_specifiers(written.attribute_specifier_seq(), &own);
    for (SyntaxElement specifier : own) {
        AttributeSubject subject = AttributeSubject::Type;
        if (!specifier.is_token() &&
            specifier.is(SyntaxKind::GnuAttributeSpecifier))
            subject = AttributeSubject::Declared;
        if (Checked checked = attributes(context, specifier, subject, effects);
            !checked)
            return checked.failure();
    }
    if (effects)
        list.object_lifetimebound =
            std::exchange(effects->lifetimebound, false);
    list.object_cv = object_cv;
    list.object_ref = object_ref;
    if (SyntaxElement removed =
            syntax::dynamic_exception_specification(written))
        dynamic_exceptions(removed, list);
    if (written.noexcept_specifier())
        if (Checked specified = noexcept_specifier(written.noexcept_specifier(),
                                                   list, declares, place);
            !specified)
            return specified.failure();
    return list;
}

/* [dcl.fct]/3: the parameter-declaration-clause of `written` (a
   parameters-and-qualifiers or a requirement-parameter-list), its
   parameters appended to `list` */
Analysed<FunctionParameters>
DeclarationRules::parameter_clause(SyntaxRef written, FunctionParameters list,
                                   DeclaratorPlace place)
{
    /* [dcl.spec.auto]/2: the invented template parameter the next parameter
       with auto declares (none: auto is refused, as in the parameters of a
       function type that the function returns) */
    Optional<TemplateParameterPosition> invented;
    if (place.abbreviated && SyntaxRef(place.abbreviated->clause) == written) {
        const AbbreviatedHead &head = *place.abbreviated;
        invented =
            head.parameters[head.parameters.size() - head.placeholders.size()]
                .position;
    }
    ScratchFrame<syntax::ParameterDeclaration> declarations(context.scratch);
    bool variadic = syntax::parameter_declarations(written, &declarations);
    list.variadic = variadic;
    SyntaxElement adjoining = syntax::adjoining_ellipsis(written);
    uint32_t left = declarations.size();
    /* (each is analysed, after a failure too: a later one naming a refused_one
       one finds it refused) */
    Failures refused_one;
    for (syntax::ParameterDeclaration declaration : declarations) {
        /* [dcl.fct]/22: an ellipsis at the end without a comma "is parsed
           as part of the abstract-declarator if the type of the parameter
           either names a template parameter pack that has not been
           expanded or contains `auto`" (one behind the declarator's own,
           A... ..., is the function's) */
        bool pack = false;
        if (--left == 0)
            pack = adjoining && !syntax::declares_pack(declaration);
        /* [ext:clang_vla]: a parameter's bounds, evaluated on entry */
        BoundsCollector bounds(context);
        auto declared =
            parameter_declaration(declaration, list, pack, place, invented);
        if (context.in_template()) {
            if (declared && bounds.any_variable()) {
                refused_one.add(context.not_yet(
                    SyntaxElement(declaration), "ext:clang_vla",
                    "a variably modified parameter of a template"));
                continue;
            }
            bounds.refuse_dependent();
        }
        if (auto written_bounds =
                bounds.take(context.location(SyntaxElement(declaration)));
            declared && written_bounds)
            context.add_parameter_bounds(context.scope(), *written_bounds);
        if (!declared) {
            refused_one.add(declared);
            syntax::ParameterDeclarationParts parts =
                syntax::parameter_declaration_parts(declaration);
            SyntaxElement named = parts.identifier;
            if (parts.declarator)
                named = parts.declarator;
            context.declarator_refused(named);
            continue;
        }
        if (pack && *declared)
            list.variadic = false;
    }
    if (refused_one) {
        context.drop_parameters(list);
        return refused_one.failed();
    }

    /* [dcl.fct]/4: "A parameter list consisting of a single unnamed
       parameter of non-dependent type void is equivalent to an empty
       parameter list.  Except for this special case, a parameter shall
       not have type cv void." */
    bool void_alone = false;
    uint32_t next = 0;
    for (Parameter parameter : context.parameter_list(list)) {
        uint32_t at = next++;
        if (!parameter.type.is_void())
            continue;
        /* (cv void is not that type) */
        if (list.count == 1 && !variadic && !parameter.name &&
            !parameter.type.qualifiers().any()) {
            void_alone = true;
            continue;
        }
        Failed failed = context.ill_formed(parameter.where, "dcl.fct",
                                           "a parameter of type void");
        if (context.errors_trapped()) {
            context.drop_parameters(list);
            return failed;
        }
        /* (the declaration, and a definition's body, is analysed all the
           same) */
        context.set_parameter_type(list, at,
                                   Type::fundamental(FundamentalType::Int));
    }
    if (void_alone) {
        context.drop_parameters(list);
        list.count = 0;
    }
    return list;
}

/*
 * [dcl.fct]/3:
 *
 *     parameter-declaration:
 *         attribute-specifier-seq_opt decl-specifier-seq declarator
 *         attribute-specifier-seq_opt decl-specifier-seq declarator = initializer-clause
 *         attribute-specifier-seq_opt decl-specifier-seq abstract-declarator_opt
 *         attribute-specifier-seq_opt decl-specifier-seq abstract-declarator_opt = initializer-clause
 *
 * one parameter, added to `list`; its name, if it has one, to the scope
 */
/* [dcl.fct.default]/5: "The default argument has the semantic constraints
   of the initializer in a declaration of a variable of the parameter type":
   analysed where it is written, checked here and converted by each call
   that uses it */
Analysed<Expression> DeclarationRules::default_argument(SyntaxElement written,
                                                        Type type,
                                                        bool immediate)
{
    Restore<bool> in_immediate(context.nesting.immediate,
                               context.nesting.immediate || immediate);
    Restore<Optional<Scope>> of(context.within.default_argument_of,
                                context.scope());
    Restore<bool> analysing(context.within.in_default_argument, true);
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Parameter,
                  .written = written,
                  .place = context.location(written)});
    /* (an initializer-clause: a braced-init-list too) */
    InitializerChecks checks(context);
    Restore<bool> later(context.within.used_later, true);
    uint32_t uses = context.default_uses.size();
    uint32_t invoked = context.pending_invocations.size();
    uint32_t objects = context.argument_object_count();
    auto value = initialization.clause(written);
    if (value)
        context.invocations_of_argument(invoked, *value);
    if (value)
        if (Checked checked =
                expanded(context, *value, value->where(), "default argument");
            !checked)
            return checked.failure();
    if (value)
        checks.keep(*value);
    /* (each call converts it, which makes the parameter's own) */
    if (value)
        context.default_argument_objects(*value, objects);
    if (value && context.scope().enclosing()->function())
        LocalClassRules(context).initializer(*value, type);
    if (!value || type.is_dependent() || value->is_type_dependent())
        return value;
    invoked = context.pending_invocations.size();
    if (auto converted = initialization.copy_initialize(type, *value);
        !converted)
        return converted.failure();
    /* (each call converts it again) */
    context.pending_invocations.truncate(invoked);
    context.uses_of(*value, uses);
    return value;
}

/* the tokens of `written`, a name, as they are spelled */
static void append_written(Context &context, DiagnosticText &out,
                           SyntaxElement written)
{
    ScratchFrame<SyntaxElement> tokens(context.scratch);
    syntax::tokens_of(written, &tokens);
    for (SyntaxElement token : tokens) {
        OwnedBuffer word;
        context.spelling(token, word.get());
        out.append(word.data(), word.size());
    }
}

Checked DeclarationRules::defines_no_type(SyntaxElement written,
                                          const char *where, bool prototype)
{
    SyntaxElement defined;
    if (written)
        defined = syntax::type_definition(written);
    if (!defined)
        return done;
    /* (clang: a parameter's is of the function's prototype, a block's of no
       named scope) */
    DiagnosticText shown;
    SyntaxElement name = syntax::defined_type_name(defined);
    SourcePosition place = context.position(context.location(defined));
    if (!name) {
        shown.append("(unnamed ");
        if (ClassSpecifier::accepts(defined.kind()))
            append_written(
                context, shown,
                syntax::class_key(ClassSpecifier(defined).class_head()));
        else
            shown.append("enum");
        context.format(shown, " at {}:{}:{})", place.file_name, place.line,
                       place.column);
        return context.ill_formed(defined, "dcl.type",
                                  "'{}' cannot be defined in {}", shown.text(),
                                  where);
    }
    auto owner = context.scope().outside_template_parameters().owner();
    if (owner && !prototype)
        if (owner->as_class() || !(owner->name() == Name(0)))
            context.format(shown, "{}::", *owner);
    append_written(context, shown, name);
    return context.ill_formed(name, "dcl.type", "'{}' cannot be defined in {}",
                              shown.text(), where);
}

/* [dcl.fct]/3, [temp.param]/1: the declarator or abstract-declarator of a
   parameter: its type (a function declarator's the function type, its own
   parameters' names gone with it, [basic.scope.param]: their region is the
   declarator's), its declarator-id if it has one and whether it declares a
   pack */
Analysed<DeclaratorMeaning>
DeclarationRules::parameter_declarator(SyntaxElement written, Type specified,
                                       DeclaratorPlace place)
{
    if (TrailingAbstractDeclarator::accepts(written.kind())) {
        auto abstract = trailing_type(
            specified, TrailingAbstractDeclarator(written), place);
        if (!abstract)
            return abstract.failure();
        return DeclaratorMeaning{
            .type = *abstract, .parameters = {}, .trailing_return = true};
    }
    if (syntax::PtrAbstractDeclarator::accepts(written.kind())) {
        auto abstract =
            abstract_declarator(written, specified, false, place.parameter);
        if (!abstract)
            return abstract.failure();
        return DeclaratorMeaning{.type = *abstract, .parameters = {}};
    }
    if (!syntax::Declarator::accepts(written.kind()))
        return context.not_yet(written, syntax_kind_subclause(written.kind()),
                               syntax_kind_name(written.kind()));
    place.pack = true;
    auto meaning = composed_declarator(written, specified, false, place);
    if (!meaning)
        return meaning;
    if (Checked checked = attributes(context, meaning->attributes,
                                     AttributeSubject::Parameter);
        !checked)
        return checked.failure();
    if (place.parameter)
        place.parameter->merge(meaning->effects);
    else if (Checked checked = no_effects(context, meaning->effects); !checked)
        return checked.failure();
    if (!meaning->function)
        return meaning;
    auto function = function_type(written, meaning->type, meaning->parameters);
    context.drop_parameters(meaning->parameters);
    if (!function)
        return function.failure();
    return DeclaratorMeaning{.id = meaning->id,
                             .type = *function,
                             .parameters = {},
                             .trailing_return = meaning->trailing_return,
                             .pack = meaning->pack};
}

/* P0847R7 (C++23's [dcl.fct]/6): "An explicit-object-parameter-declaration
   is a parameter-declaration with a this specifier.  An explicit-object-
   parameter-declaration shall appear only as the first parameter-declaration
   of a parameter-declaration-list of" a member-declarator that declares a
   member function, or a lambda-declarator (clang's words) */
Checked DeclarationRules::explicit_object_parameter(
    SyntaxElement at, syntax::ParameterDeclaration written,
    const FunctionParameters &before)
{
    if (!context.has(LanguageFeature::ExplicitObjectParameters))
        return context.ill_formed(at, "dcl.fct",
                                  "explicit object parameters are "
                                  "incompatible with C++ standards before "
                                  "C++2b");
    if (before.count)
        return context.ill_formed(at, "dcl.fct",
                                  "an explicit object parameter can only "
                                  "appear as the first parameter of the "
                                  "function");
    if (syntax::parameter_declaration_parts(written).equal)
        return context.ill_formed(at, "dcl.fct",
                                  "the explicit object parameter cannot have "
                                  "a default argument");
    Optional<Scope> around = context.scope();
    while (around && (around->is_template_parameters() ||
                      around->kind() == ScopeKind::FunctionParameters))
        around = around->enclosing();
    if (!around || around->kind() != ScopeKind::Class)
        return context.ill_formed(at, "dcl.fct",
                                  "an explicit object parameter cannot appear "
                                  "in a non-member function");
    return done;
}

/* P0847R7: the member function an explicit object parameter is of is no
   static, virtual, cv- or ref-qualified one, constructor or destructor
   (clang's words) */
Checked
DeclarationRules::explicit_object_member(const DeclaratorMeaning &meaning,
                                         bool static_, bool virtual_)
{
    ParameterList parameters = context.parameter_list(meaning.parameters);
    if (parameters.empty() || !(*parameters.begin()).explicit_object)
        return done;
    Location at = (*parameters.begin()).where;
    const char *of = "";
    if (static_)
        of = "a static";
    else if (virtual_)
        of = "a virtual";
    if (static_ || virtual_)
        return context.ill_formed(at, "dcl.fct",
                                  "an explicit object parameter cannot appear "
                                  "in {} function",
                                  of);
    if (meaning.names_constructor)
        return context.ill_formed(at, "dcl.fct",
                                  "an explicit object parameter cannot appear "
                                  "in a constructor");
    Name name = context.name(meaning.id);
    if (name.is_destructor())
        return context.ill_formed(at, "dcl.fct",
                                  "an explicit object parameter cannot appear "
                                  "in a destructor");
    if (meaning.parameters.of_object())
        return context.ill_formed(meaning.id, "dcl.fct",
                                  "explicit object member function cannot "
                                  "have '{}' qualifier",
                                  meaning.parameters.object_qualifiers());
    if (name.is_conversion())
        return context.not_yet(meaning.id, "class.conv.fct",
                               "a conversion function with an explicit object "
                               "parameter");
    return done;
}

/* [temp.res]/5: `const T::type` declares a parameter T::type of no type:
   clang's words of the typename left out */
Checked
DeclarationRules::names_parameter_type(syntax::ParameterDeclaration written)
{
    for (SyntaxElement specifier :
         syntax::decl_specifiers(written.decl_specifier_seq()))
        if (!specifier.is(StandardKeyword::Const) &&
            !specifier.is(StandardKeyword::Volatile))
            return done;
    SyntaxElement declared =
        syntax::parameter_declaration_parts(written).declarator;
    if (!declared || declared.is_token() ||
        !QualifiedId::accepts(declared.kind()))
        return done;
    QualifiedId id(declared);
    auto region = qualifier(context, id.nested_name_specifier());
    if (!region)
        return region.failure();
    if (!region->dependent || !id.identifier())
        return done;
    return context.ill_formed(id, "temp.res",
                              "missing 'typename' prior to dependent type name "
                              "'{}::{}'",
                              *region->dependent,
                              context.name(id.identifier()));
}

/* a parameter-declaration, as it is analysed */
struct DeclarationRules::WrittenParameter {
    syntax::ParameterDeclaration written;
    syntax::ParameterDeclarationParts parts;
    /* the type its decl-specifiers specify */
    Type specified;
    AliasAlignment alias;
    /* what its attributes ask */
    AttributeEffects &taken;
    /* its declarator-id, and whether it declares a parameter pack */
    SyntaxElement id;
    bool pack = false;
    /* DeclaratorPlace::immediate and deferred, of the function's */
    bool immediate = false;
    Optional<DeferredMembers &> deferred;
    Parameter made;
};

/* a declarator other than an identifier alone: the parameter's type and
   declarator-id ([dcl.meaning]) */
Checked DeclarationRules::declared_parameter(WrittenParameter &p,
                                             const DeclSpecifiers &specifiers)
{
    /* (a nested declarator's parameters invent none, and wait for no class:
       none may have a default argument) */
    auto meaning = parameter_declarator(p.parts.declarator, p.specified,
                                        {.of = DeclaratorOf::Parameter,
                                         .immediate = p.immediate,
                                         .parameter = p.taken});
    if (!meaning)
        return meaning.failure();
    if (Checked checked = attributes(context, meaning->attributes,
                                     AttributeSubject::Parameter, p.taken);
        !checked)
        return checked;
    ScratchFrame<SyntaxElement> after(context.scratch);
    syntax::trailing_gnu_attributes(p.parts.declarator, &after);
    for (SyntaxElement e : after)
        if (Checked checked =
                attributes(context, e, AttributeSubject::Parameter, p.taken);
            !checked)
            return checked;
    /* a function declarator: the parameter's type is the function
       type, its parameters' names gone with it ([basic.scope.param]:
       their region is the declarator's) */
    if (meaning->trailing_return)
        if (Checked checked = return_placeholder(specifiers, *meaning);
            !checked)
            return checked;
    p.made.type = meaning->type;
    p.id = meaning->id;
    p.pack = p.pack || meaning->pack || syntax::declares_pack(p.written);
    if (!p.id && !p.parts.declarator.is_token())
        if (SyntaxElement unnamed =
                syntax::parenthesized_pack(SyntaxRef(p.parts.declarator)))
            context.warning(context.location(unnamed), "anonymous-pack-parens",
                            "ISO C++11 requires a parenthesized pack "
                            "declaration to have a name");
    return done;
}

/* [dcl.fct]/18: the template parameter that the placeholder `generic`
   invents is the parameter's type */
Checked DeclarationRules::invented_parameter(
    WrittenParameter &p, SyntaxElement generic, bool adjoining,
    Optional<TemplateParameterPosition> &invented)
{
    carry_alias(p.made.type, p.alias);
    if (!p.made.type.has_placeholder())
        return context.not_yet(generic, "dcl.spec.auto",
                               "this declared type with auto");
    TemplateParameterPosition next = *invented;
    next.pack = p.pack || adjoining;
    p.made.type = with_placeholder(context, p.made.where, p.made.type,
                                   context.template_parameter_type(next));
    next.index++;
    invented = next;
    return done;
}

/* the type the function has the parameter with */
Checked DeclarationRules::parameter_adjusted(WrittenParameter &p,
                                             SyntaxElement object,
                                             bool adjoining)
{
    /* [dcl.fct]/5 (Context::adjusted_parameter).  The parameter's
       top-level cv-qualifiers stay on it, for the function body; the
       function's parameter-type-list is "after ... deleting any top-level
       cv-qualifiers", which ParameterList's comparison and the mangling
       read unqualified */
    if (Checked checked =
            unqualified_function(SyntaxElement(p.written), p.made.type,
                                 "non-member function of type");
        !checked)
        return checked;
    Type before_adjustment = p.made.type;
    bool specified_space =
        before_adjustment.element_type().qualifiers().space ||
        p.taken.take_space().at;
    p.made.adjustment = Context::adjustment_of(p.made.type);
    p.made.type = context.adjusted_parameter(p.made.type);
    /* [dcl.fct]/21: "A declarator-id or abstract-declarator containing an
       ellipsis shall only be used in a parameter-declaration.  When it is
       part of a parameter-declaration-clause, the parameter-declaration
       declares a function parameter pack" ("whose type T contains"
       a template parameter pack, else ill-formed): its type the expansion
       of the declared one */
    bool names_pack = has_unexpanded_pack(context, p.made.type);
    /* (the pack is in the array bound the adjustment drops: each element
       is adjusted) */
    if (!names_pack && has_unexpanded_pack(context, before_adjustment)) {
        names_pack = true;
        p.made.type = before_adjustment;
    }
    if (!p.pack && adjoining && names_pack && !p.id)
        p.pack = true;
    if (p.pack && !names_pack)
        return context.ill_formed(p.written, "dcl.fct",
                                  "type '{}' of function parameter pack does "
                                  "not contain any unexpanded parameter "
                                  "packs",
                                  p.made.type);
    if (p.pack && object)
        return context.ill_formed(object, "dcl.fct",
                                  "the explicit object parameter cannot be a "
                                  "function parameter pack");
    /* [ext:clang_address_space] */
    if (specified_space) {
        SyntaxElement where = p.written;
        if (p.id)
            where = p.id;
        return context.ill_formed(where, "ext:clang_address_space",
                                  "parameter may not be qualified with an "
                                  "address space");
    }
    if (half_by_value(context, p.made.type)) {
        SyntaxElement where = p.written;
        if (p.id)
            where = p.id;
        return context.ill_formed(
            where, "ext:clang_float16",
            "parameters cannot have __fp16 type; did you forget * ?");
    }
    if (p.pack)
        p.made.type = context.pack_expansion(p.made.type);
    return done;
}

Checked DeclarationRules::parameter_attributes(WrittenParameter &p)
{
    p.made.object_size = std::exchange(p.taken.object_size, uint8_t{0});
    if (p.taken.nonnull_pointer)
        p.made.null_argument = NullArgument::Qualified;
    if (p.taken.nonnull)
        p.made.null_argument = NullArgument::Named;
    p.made.lifetimebound = p.taken.lifetimebound;
    /* [ext:gnu_attributes] the object's alignment, or of a pointer, its
       pointee's (Lowering::pointee_alignment) */
    if (auto pointer = p.made.type.as_pointer();
        (pointer && pointer->pointee() == p.specified) ||
        kept_alias(p.specified, p.made.type, p.alias).bytes)
        p.made.alias_alignment = p.alias.bytes;
    if (!p.taken.symbol.asks_nothing() || p.taken.mode || p.taken.vector.at ||
        p.taken.condition_count || p.taken.diagnose_count)
        if (Checked checked = no_effects(context, p.taken); !checked)
            return checked;
    if (p.made.object_size && !p.made.type.is_dependent() &&
        !p.made.type.as_pointer())
        return context.ill_formed(
            p.written, "ext:gnu_attributes",
            "'pass_object_size' attribute only applies to constant pointer "
            "arguments");
    return done;
}

/* [basic.scope.param]/1, [basic.scope.pdecl]/1: in scope after its
   declarator, before its default argument */
void DeclarationRules::name_parameter(WrittenParameter &p)
{
    Name name = context.name(p.id);
    /* [basic.scope.declarative]/4: two parameters of one name are two
       entities of one name in one region (the clause's own scope, whose
       variables are its parameters; a class may be declared there too) */
    for (Declaration earlier : context.declared_in(context.scope(), name))
        if (earlier.as_variable()) {
            /* (the function is declared all the same, for the errors of
               its body) */
            (void)context.ill_formed(p.id, "basic.scope.declarative",
                                     "two parameters of one name");
            name = Name(0);
            break;
        }
    p.made.where = context.location(p.id);
    p.made.name = name;
    redeclared_parameter(context, p.made.where, name);
    Variable declared =
        context.declare_variable(p.made.where, name, p.made.type,
                                 {.duration = StorageDuration::Automatic,
                                  .constexpr_ = false,
                                  .internal = false,
                                  .defined = true,
                                  .inline_ = false});
    context.align_parameter(declared, p.made.type, p.made.alias_alignment);
}

/* [dcl.fct.default]: ... of the function's `position`th parameter */
Checked DeclarationRules::parameter_default(WrittenParameter &p,
                                            uint32_t position)
{
    /* /3: "A default argument shall not be specified for a template
       parameter pack or a function parameter pack" (reported: the parameter
       has none) */
    if (p.pack) {
        context.ill_formed(p.parts.equal, "dcl.fct.default",
                           "parameter pack cannot have a default argument");
        return done;
    }
    p.made.has_default = true;
    /* (a syntax error, reported, left nothing there: a call that uses it
       finds none) */
    p.made.default_refused = !p.parts.default_argument;
    if (p.made.default_refused) {
        if (p.deferred)
            context.parameter_default_refused(p.made.where);
        return done;
    }
    /* [class.mem]/7: a member's is a complete-class context */
    if (p.deferred)
        p.deferred->await({.initializer = p.parts.default_argument,
                           .list = context.scope().index(),
                           .parameter = position,
                           .function = none_value,
                           .around = none_value});
    else {
        auto value = default_argument(p.parts.default_argument, p.made.type,
                                      p.immediate);
        if (!value)
            return value.failure();
        p.made.default_argument = *value;
    }
    return done;
}

Analysed<bool> DeclarationRules::parameter_declaration(
    syntax::ParameterDeclaration written, FunctionParameters &list,
    bool adjoining, DeclaratorPlace of,
    Optional<TemplateParameterPosition> &invented)
{
    /* [dcl.fct]/3: "The optional attribute-specifier-seq in a
       parameter-declaration appertains to the parameter" */
    /* (GNU's among the specifiers and after a ptr-operator too) */
    AttributeEffects taken = no_attribute_effects;
    /* OPTIMIZATION: most have none of what is asked of the others */
    bool plain = SyntaxRef(written).has(SyntaxFact::Plain);
    if (!plain)
        if (Checked checked =
                attributes(context, written.attribute_specifier_seq(),
                           AttributeSubject::Parameter, taken);
            !checked)
            return checked.failure();
    /* (C++23's [dcl.fct]/6, no grammar of C++20: the parse keeps `this`,
       LanguageFeature::ExplicitObjectParameters) */
    SyntaxElement object;
    if (!plain)
        object = syntax::explicit_object(written);
    if (object)
        if (Checked checked = explicit_object_parameter(object, written, list);
            !checked)
            return checked.failure();
    /* (no typedef, constexpr or consteval: [dcl.typedef]/1,
       [dcl.constexpr]/1) */
    AliasAlignment alias;
    /* [dcl.spec.auto]/2: "The auto type-specifier ... of a
       parameter-declaration ... designates a placeholder type" for an
       invented template parameter */
    SyntaxElement generic;
    if (invented && !plain)
        generic = syntax::placeholder_parameter(written);
    /* [dcl.fct]/13 (clang's words) */
    if (!SyntaxRef(written.decl_specifier_seq()).has(SyntaxFact::Plain)) {
        if (Checked checked = defines_no_type(written.decl_specifier_seq(),
                                              "a parameter type", true);
            !checked)
            return checked.failure();
        if (Checked named = names_parameter_type(written); !named)
            return named.failure();
    }
    DeclSpecifiers specifiers{.placeholder_allowed = true};
    Analysed<Type> type = Type::placeholder();
    specifiers.constrains = false;
    bool folded_before = std::exchange(context.alias_folded, false);
    Context::UnnamedTypes before = context.unnamed_types;
    SpecifiersPlace place{.alias = alias,
                          .parameter = taken,
                          .without_placeholder = "in function prototype",
                          .deferred = of.deferred};
    if (generic || (!plain && syntax::has_trailing_return(written)))
        type = decl_specifier_seq(written.decl_specifier_seq(), true,
                                  specifiers, place);
    else
        type = decl_specifier_seq(written.decl_specifier_seq(), true,
                                  none_value, place);
    /* (of the type specified, written before it) */
    if (type && !plain)
        type = vector_type(context, taken.take_vector(), *type);
    if (type && !plain)
        type = in_address_space(context, taken.take_space(), *type);
    if (generic)
        taken.merge(specifiers.effects);
    bool refused = !type && context.unnamed_types.unknown != before.unknown;
    if (!type && (refused || context.unnamed_types.missing != before.missing))
        type = Type::fundamental(FundamentalType::Int);
    if (!type)
        return type.failure();
    WrittenParameter p{
        .written = written,
        .parts = syntax::parameter_declaration_parts(written),
        .specified = *type,
        .alias = alias,
        .taken = taken,
        .id = {},
        .immediate = of.immediate,
        .deferred =
            of.deferred, /* (an unnamed parameter is where its omitted declarator
                          would be) */
        .made = {.type = *type,
                 .where = context.location_after(
                     SyntaxRef(written.decl_specifier_seq())),
                 .explicit_object = static_cast<bool>(object)}};
    p.id = p.parts.identifier;
    p.pack = static_cast<bool>(p.parts.ellipsis);
    if (plain) {
        SyntaxElement declarator = p.parts.declarator;
        while (declarator && !declarator.is_token()) {
            syntax::PlainPointer pointer = syntax::plain_pointer(declarator);
            auto made = ptr_operator(pointer.ptr_operator, p.made.type, false,
                                     none_value, taken);
            if (!made)
                return made.failure();
            p.made.type = *made;
            declarator = pointer.inner;
        }
        if (declarator)
            p.id = declarator;
    } else if (p.parts.declarator)
        if (Checked checked = declared_parameter(p, specifiers); !checked)
            return checked.failure();
    p.made.written_by_alias =
        context.alias_folded && context.collecting_obligations &&
        !context.keeps_aliases && !generic && !p.made.type.is_dependent();
    context.alias_folded = context.alias_folded || folded_before;
    if (generic)
        if (Checked checked =
                invented_parameter(p, generic, adjoining, invented);
            !checked)
            return checked.failure();
    if (Checked checked = parameter_adjusted(p, object, adjoining); !checked)
        return checked.failure();
    if (Checked checked = parameter_attributes(p); !checked)
        return checked.failure();
    if (p.id)
        name_parameter(p);
    if (p.parts.equal)
        if (Checked checked = parameter_default(p, list.count); !checked)
            return checked.failure();
    if (p.made.written_by_alias)
        p.made.written_by_alias = keep_aliases(written, p.made.where);
    context.add_parameter(list, p.made);
    if (refused && p.id)
        context.parameter_refused(p.made.where);
    return p.pack;
}

/* [impl.clang]: the parameter `written` read again, its alias templates'
   specializations kept (Context::keeps_aliases), for the parameter declared
   `where` */
bool DeclarationRules::keep_aliases(syntax::ParameterDeclaration written,
                                    Location where)
{
    Diagnostics::Trap trap(context);
    Restore<bool> kept(context.keeps_aliases, true);
    uint32_t obliged = context.obligations.size();
    AttributeEffects again;
    auto type = decl_specifier_seq(written.decl_specifier_seq(), true,
                                   none_value, {.parameter = again});
    SyntaxElement around =
        syntax::parameter_declaration_parts(written).declarator;
    if (type && around) {
        auto meaning = parameter_declarator(
            around, *type, {.of = DeclaratorOf::Parameter, .parameter = again});
        if (meaning)
            type = meaning->type;
        else
            type = meaning.failure();
    }
    context.obligations.truncate(obliged);
    if (!type)
        return false;
    Type kept_type = context.adjusted_parameter(*type);
    if (!TemplateRules(context).record_aliases(kept_type, where))
        return false;
    /* (an alias of a type that is adjusted, [dcl.fct]/5: what the parameter
       has is no longer the alias's) */
    if (auto named = context.written_by_alias(kept_type)) {
        Type plain = context.bound_type(named->plain);
        if (plain.as_array() || plain.as_function_type() ||
            plain.qualifiers().any())
            return false;
    }
    context.written_parameters.append(
        {.where = where, .type = kept_type.stored()});
    return true;
}

/* [ext:clang_vla] clang's and GCC's variable length array in C++: the
   array of a bound that is no constant expression, evaluated where its type
   is written and converted to std::size_t, with clang's "variable length
   arrays in C++ are a Clang extension" and the notes of why the bound is no
   constant.  Who writes the type takes the bounds (BoundsCollector); where
   none takes them it is not yet analysed */
static Analysed<Type> variable_length_array(Context &context,
                                            SyntaxElement bound,
                                            Expression prvalue, Type element,
                                            SyntaxElement declared)
{
    ScopeKind scope = context.scope().kind();
    if (scope == ScopeKind::Class ||
        (!context.vla.collecting && scope != ScopeKind::Namespace))
        return context.not_yet(bound, "ext:clang_vla",
                               "a variable length array here");
    context.extension_warning(
        context.location(bound), "vla-cxx-extension",
        "variable length arrays in C++ are a Clang extension");
    InitializationRules(context).explain_not_constant(prvalue, prvalue.type());
    /* [ext:clang_vla] at namespace scope the bound's folded value makes it
       an array after all, with clang's warning */
    if (scope == ScopeKind::Namespace) {
        if (auto folded = DeclarationRules(context).folded_bound(prvalue)) {
            SyntaxElement at = declared;
            if (!at)
                at = bound;
            context.extension_warning(
                context.location(at), "gnu-folding-constant",
                "variable length array folded to constant array "
                "as an extension");
            return context.array_of(element, folded);
        }
        if (!context.vla.collecting)
            return context.not_yet(bound, "ext:clang_vla",
                                   "a variable length array here");
    }
    context.coroutine.variable_length = context.location(bound);
    /* the bound as std::size_t */
    Expression size =
        ConversionRules(context).integral(prvalue, context.size_type());
    Type made = context.variable_array_of(element, size);
    context.vla.written.append(made);
    return made;
}

/* [ext:clang_vla] the number of elements a bound that is no constant
   expression folds to, if it does */
Optional<uint64_t> DeclarationRules::folded_bound(Expression bound)
{
    EvaluationResult folded =
        Evaluator(context, EvaluationPurpose::StaticData).fold_integer(bound);
    uint64_t n = folded.value.low;
    if (folded.status != EvaluationStatus::Value || n > INT32_MAX)
        return none_value;
    return n;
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
        return ConversionFunctionRules(*this).conversion_specifiers(specifiers,
                                                                    meaning.id);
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

/* [over.oper]/1: `name`, an operator-function-id at `id` whose declarator
   declares no function ([over.literal], [class.conv.fct] too; clang's
   words) */
Failed DeclarationRules::names_no_function(SyntaxElement id, Name name,
                                           DeclaratorOf of,
                                           Optional<Type> converted_to)
{
    if (of == DeclaratorOf::Typedef)
        return context.ill_formed(id, "dcl.typedef",
                                  "typedef name must be an identifier");
    const char *what = "variable or data member";
    if (of == DeclaratorOf::Parameter)
        what = "parameter";
    if (converted_to)
        return context.ill_formed(id, "class.conv.fct",
                                  "'operator {}' cannot be the name of a {}",
                                  *converted_to, what);
    return context.ill_formed(id, "over.oper",
                              "'{}' cannot be the name of a {}", name, what);
}

} // namespace cplusplus::sema

} // extern "C++"
