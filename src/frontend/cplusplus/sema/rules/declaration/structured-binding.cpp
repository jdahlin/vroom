/*
 * structured-binding.cpp: [dcl.struct.bind] Structured binding declarations.
 *
 *     simple-declaration:
 *         attribute-specifier-seq_opt decl-specifier-seq ref-qualifier_opt [ identifier-list ] initializer ;
 *
 * /1's variable e is a variable of the model under a name no lookup asks for
 * ("[]"), followed in its scope by the bindings: variables that have an
 * lvalue, binding(), in place of an object.  In a template they are of a
 * dependent type, and each instantiation makes them again (Substitution's
 * declaration_statement) from e's initializer.
 *
 * Not analysed: thread_local; with static storage duration, /1's array
 * copied and /4's variables; a bit-field bound.
 */
module;

#include <array>
#include <stdint.h>

module cplusplus;

import :internal;
import :rules_declaration;
import :rules_basic;
import :rules_class;
import :rules_expression;
import :rules_initialization;
import :rules_template;
import :context;

extern "C++" {

namespace cplusplus::sema
{

namespace
{

/* the identifiers of an identifier-list as they are found, no scratch
   frame opened after the names' */
struct BoundNames {
    Context &context;
    ScratchFrame<BoundName> &names;
    bool maybe_unused = false;
    /* the `...` before the next, and the first of them */
    Optional<Location> pack, first_pack;
    Failures failed;
    void ellipsis(SyntaxElement written)
    {
        pack = context.location(written);
    }
    void append(SyntaxElement identifier)
    {
        if (pack)
            pack_named();
        names.append({.name = context.name(identifier),
                      .where = context.location(identifier),
                      .pack = pack.has_value(),
                      .maybe_unused = maybe_unused});
        pack = none_value;
    }
    /* [ext:clang_structured_binding_attributes]: of the last identifier */
    void attributed(SyntaxElement written)
    {
        if (!context.has(LanguageFeature::StructuredBindingAttributes))
            context.extension_warning(
                context.location(written), "c++26-extensions",
                "an attribute specifier sequence attached to a structured "
                "binding declaration is a C++2c extension");
        AttributeEffects asked;
        Checked checked = attributes(context, AttributeSpecifierSeq(written),
                                     AttributeSubject::Variable, asked);
        if (checked && (asked.symbol.alignment || asked.symbol.alignas_))
            checked = context.ill_formed(
                written, "dcl.align",
                "'alignas' attribute only applies to variables, data members "
                "and tag types");
        if (checked)
            checked = no_effects(context, asked);
        if (!checked) {
            failed.add(checked.failure());
            return;
        }
        BoundName last = names.back();
        last.advice = asked.symbol.advice;
        last.maybe_unused =
            last.maybe_unused || asked.symbol.advice.maybe_unused;
        names.set(names.size() - 1, last);
    }
    /* [ext:clang_structured_binding_packs]: one of a declaration, in a
       template */
    void pack_named()
    {
        if (!context.has(LanguageFeature::StructuredBindingPacks))
            context.extension_warning(*pack, "c++26-extensions",
                                      "structured binding packs are a C++2c "
                                      "extension ");
        if (first_pack) {
            failed.add(context.ill_formed(*pack, "dcl.struct.bind",
                                          "multiple packs in structured "
                                          "binding declaration"));
            context.note(*first_pack, "previous binding pack specified here");
            return;
        }
        first_pack = pack;
        if (!context.in_template())
            failed.add(
                context.ill_formed(*pack, "dcl.struct.bind",
                                   "pack declaration outside of template"));
    }
};

} // namespace

/* /1: the names of the identifier-list of `written`, a simple-declaration or
   a for-range-declaration, and the type e is declared with: `type` or a
   reference to it */
template <class Written>
Analysed<Type>
DeclarationRules::bound_names(Written written, Type type, bool constrained,
                              bool maybe_unused, ScratchFrame<BoundName> *names)
{
    if (!type.is_placeholder() || constrained)
        return context.ill_formed(written, "dcl.struct.bind",
                                  "structured binding declaration cannot be "
                                  "declared with type '{}'; declared type "
                                  "must be 'auto' or reference to 'auto'",
                                  type);
    BoundNames found{.context = context,
                     .names = *names,
                     .maybe_unused = maybe_unused,
                     .pack = none_value,
                     .first_pack = none_value,
                     .failed = {}};
    syntax::StructuredBindingParts parts =
        syntax::structured_binding_parts(written, &found);
    if (!context.has(LanguageFeature::StructuredBindings))
        context.extension_warning(
            context.location(syntax::structured_binding_first(written)),
            "c++17-extensions",
            "structured binding declarations are a C++17 extension");
    /* [ext:clang_empty_structured_binding] */
    if (names->empty())
        context.extension_warning(
            context.location(syntax::structured_binding_first(written)),
            "empty-decomposition",
            "ISO C++17 does not allow a structured binding group to be empty");
    Failures failed = found.failed;
    for (uint32_t i = 0; i < names->size(); i++) {
        BoundName bound = (*names)[i];
        /* [basic.scope.declarative]/4: one entity of a name in the region */
        auto earlier = context.scope().find(bound.name);
        bool again = static_cast<bool>(earlier);
        for (uint32_t k = 0; k < i; k++)
            again = again || (*names)[k].name == bound.name;
        if (again && !(context.scope().is_block() &&
                       NameLookup::placeholder_again(context, bound.name,
                                                     bound.where, earlier)))
            failed.add(context.ill_formed(bound.where,
                                          "basic.scope.declarative",
                                          "redefinition of '{}'", bound.name));
    }
    if (failed)
        return failed.failed();
    /* ([impl.clang]: the names are declared as without the ptr-operators) */
    if (parts.pointer) {
        Type pointer = type;
        ScratchFrame<SyntaxElement> operators(context.scratch);
        syntax::structured_binding_pointers(written, &operators);
        for (SyntaxElement op : operators) {
            if (op.is_token())
                pointer = context.pointer_to(pointer);
            else if (auto built =
                         ptr_operator(syntax::PtrOperator(op), pointer, false))
                pointer = *built;
        }
        if (parts.lvalue_reference || parts.rvalue_reference)
            pointer = context.reference_to(pointer, parts.lvalue_reference);
        context.ill_formed(syntax::structured_binding_bracket(written),
                           "dcl.struct.bind",
                           "structured binding declaration cannot be declared "
                           "with type '{}'; declared type must be 'auto' or "
                           "reference to 'auto'",
                           pointer);
        return type;
    }
    if (parts.lvalue_reference || parts.rvalue_reference)
        return context.reference_to(type, parts.lvalue_reference);
    return type;
}

Checked DeclarationRules::structured_binding(syntax::SimpleDeclaration written)
{
    DeclSpecifiers specifiers{.attributes = written.attribute_specifier_seq(),
                              .placeholder_allowed = true,
                              .thread_allowed = true};
    auto type =
        decl_specifier_seq(written.decl_specifier_seq(), true, specifiers);
    if (!type)
        return type.failure();
    AttributeEffects asked;
    if (Checked checked = attributes(context, specifiers.attributes,
                                     AttributeSubject::Declared, asked);
        !checked)
        return checked.failure();
    if (Checked checked = no_effects(context, asked); !checked)
        return checked.failure();
    bool maybe_unused = asked.symbol.advice.maybe_unused ||
                        specifiers.effects.symbol.advice.maybe_unused;
    /* [dcl.pre]/8: "If the decl-specifier-seq contains any decl-specifier
       other than static, thread_local, auto ([dcl.spec.auto]), or
       cv-qualifiers, the program is ill-formed." */
    bool other = specifiers.typedef_ || specifiers.inline_ ||
                 specifiers.friend_ || specifiers.virtual_ ||
                 specifiers.explicit_ ||
                 specifiers.constexpr_.kind != ConstexprKind::None ||
                 specifiers.storage.kind == StorageClass::Extern;
    if (other)
        return context.ill_formed(written, "dcl.pre",
                                  "structured binding declaration cannot be "
                                  "declared with this specifier");
    ScratchFrame<BoundName> names(context.scratch);
    auto declared = bound_names(written, *type,
                                static_cast<bool>(specifiers.type_constraint),
                                maybe_unused, &names);
    if (!declared)
        return declared.failure();
    if (!written.initializer())
        return context.ill_formed(written, "dcl.struct.bind",
                                  "structured binding declaration requires an "
                                  "initializer");
    auto initial = PlaceholderRules(context).placeholder_initializer(
        written, specifiers.placeholder, written.initializer());
    if (!initial)
        return initial.failure();
    bool block = context.scope().is_block();
    bool static_ = specifiers.storage.kind == StorageClass::Static;
    /* [basic.link]/3.2 */
    bool const_internal = type->is_const() && context.const_is_internal();
    VariableSpecifics specifics{.duration = StorageDuration::Static,
                                .constexpr_ = false,
                                .internal =
                                    !block && (static_ || const_internal),
                                .defined = true,
                                .thread_ = specifiers.thread_storage()};
    /* [dcl.stc]/3: thread_local alone is static of a block's variable */
    if (block && !static_ && !specifiers.thread_)
        specifics.duration = StorageDuration::Automatic;
    return StructuredBindingRules(context).bind(
        context.location(syntax::structured_binding_bracket(written)),
        *declared, *initial, specifics, names,
        EqualInitializer::accepts(written.initializer().kind()));
}

/* [stmt.ranged]/1: "for-range-declaration = * begin ;" of an
   identifier-list: the type of e, its placeholder not deduced yet */
Analysed<Type>
DeclarationRules::range_bindings(cplusplus::ForRangeDeclaration written,
                                 ScratchFrame<BoundName> *names)
{
    DeclSpecifiers specifiers{.attributes = written.attribute_specifier_seq(),
                              .placeholder_allowed = true};
    auto type =
        decl_specifier_seq(written.decl_specifier_seq(), true, specifiers);
    if (!type)
        return type.failure();
    AttributeEffects asked;
    if (Checked checked = attributes(context, specifiers.attributes,
                                     AttributeSubject::Declared, asked);
        !checked)
        return checked.failure();
    if (Checked checked = no_effects(context, asked); !checked)
        return checked.failure();
    bool maybe_unused = asked.symbol.advice.maybe_unused ||
                        specifiers.effects.symbol.advice.maybe_unused;
    if (Checked checked =
            only_type_specifiers(specifiers, "for-range-declaration");
        !checked)
        return checked.failure();
    if (specifiers.constexpr_.kind != ConstexprKind::None)
        return context.ill_formed(specifiers.constexpr_.at, "dcl.pre",
                                  "structured binding declaration cannot be "
                                  "declared with this specifier");
    return bound_names(written, *type,
                       static_cast<bool>(specifiers.type_constraint),
                       maybe_unused, names);
}

/* a variable of the implementation's, under a name no lookup asks for */
Variable
StructuredBindingRules::unnamed_variable(Location at, Type type,
                                         const VariableSpecifics &specifics)
{
    return context.declare_variable(at, context.name_of("[]"), type, specifics);
}

/* /1: "A structured binding declaration introduces the identifiers v0, v1,
   v2, ... of the identifier-list as names ([basic.scope.declarative]) of
   structured bindings": e, of the type deduced for `declared`, and the
   bindings */
Checked StructuredBindingRules::bind(Location at, Type declared,
                                     Expression initial,
                                     const VariableSpecifics &specifics,
                                     const ScratchFrame<BoundName> &names,
                                     bool copies_elements)
{
    /* [temp.dep]: made by each instantiation */
    auto enclosing = context.enclosing_function();
    if ((enclosing && enclosing->is_templated()) ||
        initial.type().is_dependent()) {
        if (Checked counted = known_bindings(at, declared, initial, names);
            !counted)
            return counted;
        Variable e = unnamed_variable(at, context.dependent_type(), specifics);
        context.deduced_when_instantiated(e, declared);
        context.initialize_variable(e, initial);
        context.local_declared(e);
        Expression object = new (context) VariableName(at, e);
        for (BoundName name : names) {
            Type bound = context.dependent_type();
            if (name.pack)
                bound = context.pack_expansion(bound);
            declare_binding(name, bound, object, specifics);
        }
        return done;
    }
    Optional<Variable> e;
    if (initial.type().as_array() && !declared.as_reference()) {
        auto copied = array_binding_object(at, declared, initial, specifics,
                                           copies_elements);
        if (!copied)
            return copied.failure();
        e = *copied;
    } else {
        Name first(0);
        if (!names.empty())
            first = names[0].name;
        auto deduced = PlaceholderRules(context).deduced_type(
            at, first, declared, initial);
        if (!deduced)
            return deduced.failure();
        DeclarationRules declarations(context);
        if (Checked kept = VariableRules(declarations)
                               .alias_not_kept(at, deduced->completed, initial);
            !kept)
            return kept.failure();
        Type type = deduced->completed;
        if (auto class_ = type.as_class())
            if (Checked checked = AccessRules(context).destructor_accessible(
                    at, *class_, AccessRules::Destroyed::Variable);
                !checked)
                return checked.failure();
        InitializationRules initialization(
            context, {.kind = InitializedEntity::Kind::Variable, .place = at});
        auto value = initialization.copy_initialize(type, initial);
        if (!value)
            return value.failure();
        e = unnamed_variable(at, type, specifics);
        context.initialize_variable(*e, *value);
    }
    context.local_declared(*e);
    return bind_elements(*e, specifics, names);
}

/* [temp.res]/8: in a template, the names bound to `initial` of a type that
   does not depend on its parameters are counted already */
Checked
StructuredBindingRules::known_bindings(Location at, Type declared,
                                       Expression initial,
                                       const ScratchFrame<BoundName> &names)
{
    Type type = initial.type();
    if (type.is_dependent() || initial.is_type_dependent())
        return done;
    if (auto c = type.as_class(); c && c->is_pattern())
        return done;
    /* (/1: E has the declaration's cv-qualifiers) */
    type = context.qualified(type, declared.without_reference().qualifiers());
    auto count = binding_size(at, type);
    if (!count)
        return count.failure();
    if (!*count)
        return done;
    ScratchFrame<BoundName> each(context.scratch);
    return as_many_names(at, type, **count, names, each);
}

/* /1: "If the assignment-expression in the initializer has array type A and
   no ref-qualifier is present, e is defined by
   attribute-specifier-seq_opt S cv A e ; and each element is
   copy-initialized or direct-initialized from the corresponding element of
   the assignment-expression as specified by the form of the initializer":
   the array evaluated once, a reference bound to it */
Analysed<Variable> StructuredBindingRules::array_binding_object(
    Location at, Type declared, Expression initial,
    const VariableSpecifics &specifics, bool copies_elements)
{
    /* (a name's value is itself, evaluated again without effect) */
    bool named = initial.kind() == ExpressionKind::Name;
    Type source = initial.type();
    ArrayType array = *source.as_array();
    if (!array.has_bound() || array.is_variable())
        return context.not_yet(at, "dcl.struct.bind",
                               "a copied array without a constant bound");
    /* [dcl.init]/17.6.1: a prvalue initializes e itself */
    if (initial.is_prvalue()) {
        Variable e = unnamed_variable(
            at, context.qualified(source, declared.qualifiers()), specifics);
        context.initialize_variable(e, initial);
        return e;
    }
    /* (no reference to it is an object of static storage duration: the
       bytes copied at once) */
    if (specifics.duration == StorageDuration::Static && !named) {
        auto c = source.element_type().as_class();
        if (source.is_volatile() || (c && c->has_nontrivial_copy()))
            return context.not_yet(at, "dcl.struct.bind",
                                   "a copied array of static storage duration "
                                   "whose elements a constructor copies");
        Type whole = context.array_of(
            context.qualified(array.element(), declared.qualifiers()),
            array.bound());
        Variable e = unnamed_variable(at, whole, specifics);
        context.initialize_variable(e, new (context) ArrayCopy(initial, whole));
        return e;
    }
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Variable, .place = at});
    Type reference = context.reference_to(source, initial.is_lvalue());
    auto bound = initialization.copy_initialize(reference, initial);
    if (!bound)
        return bound.failure();
    Expression source_object = initial;
    if (!named) {
        VariableSpecifics copied = specifics;
        copied.copied_array = true;
        Variable from = unnamed_variable(at, reference, copied);
        context.initialize_variable(from, *bound);
        source_object = new (context) VariableName(at, from);
    }
    Type element = context.qualified(array.element(), declared.qualifiers());
    if (auto c = element.element_type().as_class();
        element.as_array() || (c && c->has_nontrivial_copy())) {
        Type whole = context.array_of(element, array.bound());
        auto copied = initialization.array_copied(at, whole, source_object,
                                                  copies_elements);
        if (!copied)
            return copied.failure();
        Variable e = unnamed_variable(at, whole, specifics);
        context.initialize_variable(e, *copied);
        return e;
    }
    ScratchFrame<Expression> elements(context.scratch);
    for (uint64_t i = 0; i < array.bound(); i++) {
        auto value = element_of(source_object, static_cast<uint32_t>(i));
        if (!value)
            return value.failure();
        auto copied = initialization.copy_initialize(element, *value);
        if (!copied)
            return copied.failure();
        elements.append(*copied);
    }
    Type type = context.array_of(element, array.bound());
    Variable e = unnamed_variable(at, type, specifics);
    context.initialize_variable(e, new (context)
                                       ArrayInitialization(at, type, elements));
    return e;
}

/* [expr.sub]/1: element `i` of `array` */
Analysed<Expression> StructuredBindingRules::element_of(Expression array,
                                                        uint32_t i)
{
    Location at = array.where();
    return ExpressionRules(context).subscript_values(
        at, array,
        new (context)
            LiteralExpression(at, Type::fundamental(context.size_type()), i,
                              LiteralCategory::Integer));
}

void StructuredBindingRules::declare_binding(BoundName name, Type type,
                                             Expression lvalue,
                                             const VariableSpecifics &specifics)
{
    redeclared_parameter(context, name.where, name.name);
    Variable binding =
        context.declare_variable(name.where, name.name, type, specifics);
    context.bind_variable(binding, lvalue);
    binding.add_advice(context, name.advice);
    if (name.maybe_unused)
        context.reference(binding);
    context.local_declared(binding);
}

/* /3: "the number of elements in the identifier-list shall be equal to the
   number of elements of E"; `each`: the name of each element */
Checked
StructuredBindingRules::as_many_names(Location at, Type type, uint64_t count,
                                      const ScratchFrame<BoundName> &written,
                                      ScratchFrame<BoundName> &each)
{
    /* [ext:clang_structured_binding_packs]: a pack is a name of each element
       the others leave */
    uint32_t names = written.size();
    bool pack = false;
    for (BoundName name : written)
        pack = pack || name.pack;
    if (count == names || (pack && count + 1 >= names)) {
        for (BoundName name : written) {
            uint64_t repeated = 1;
            if (name.pack)
                repeated = count + 1 - names;
            for (uint64_t i = 0; i < repeated; i++)
                each.append(name);
        }
        return done;
    }
    const char *elements = "elements";
    if (count == 1)
        elements = "element";
    const char *only = "";
    if (names < count)
        only = "only ";
    if (!names)
        return context.ill_formed(at, "dcl.struct.bind",
                                  "type '{}' binds to {} {}, but no names "
                                  "were provided",
                                  type, common::Int128{count}, elements);
    const char *provided = "names were";
    if (names == 1)
        provided = "name was";
    return context.ill_formed(at, "dcl.struct.bind",
                              "type '{}' binds to {} {}, but {}{} {} "
                              "provided",
                              type, common::Int128{count}, elements, only,
                              common::Int128{names}, provided);
}

/* /2: "Let cv denote the cv-qualifiers in the decl-specifier-seq ... E is
   the type of the entity e": what each name is bound to, by the kind of E
   (/3 arrays, /4 tuple-like classes, /5 other classes) */
Checked
StructuredBindingRules::bind_elements(Variable e,
                                      const VariableSpecifics &specifics,
                                      const ScratchFrame<BoundName> &names)
{
    Location at = e.where();
    Expression object = new (context) VariableName(at, e);
    Type type = object.type();
    ScratchFrame<BoundName> each(context.scratch);
    if (auto array = type.as_array()) {
        if (!array->has_bound() || array->is_variable())
            return context.not_yet(at, "dcl.struct.bind",
                                   "an array without a constant bound");
        if (Checked checked =
                as_many_names(at, type, array->bound(), names, each);
            !checked)
            return checked.failure();
        uint32_t i = 0;
        for (BoundName name : each) {
            auto element = element_of(object, i++);
            if (!element)
                return element.failure();
            declare_binding(name, element->type(), *element, specifics);
        }
        return done;
    }
    /* [ext:clang_ext_vector_type], [ext:gnu_vector_size]: a vector's lanes */
    if (auto vector = type.as_vector()) {
        if (Checked checked =
                as_many_names(at, type, vector->lanes(), names, each);
            !checked)
            return checked.failure();
        uint32_t i = 0;
        for (BoundName name : each) {
            auto lane = element_of(object, i++);
            if (!lane)
                return lane.failure();
            declare_binding(name, lane->type(), *lane, specifics);
        }
        return done;
    }
    /* [ext:gnu_complex]: its real and its imaginary part */
    if (type.as_complex()) {
        if (Checked checked = as_many_names(at, type, 2, names, each); !checked)
            return checked.failure();
        UnaryOperator which = UnaryOperator::Real;
        for (BoundName name : each) {
            auto part =
                ExpressionRules(context).complex_part(at, which, object);
            if (!part)
                return part.failure();
            declare_binding(name, part->type(), *part, specifics);
            which = UnaryOperator::Imag;
        }
        return done;
    }
    auto class_ = type.as_class();
    if (!class_)
        return context.ill_formed(at, "dcl.struct.bind",
                                  "cannot bind non-class, non-array type '{}'",
                                  type);
    if (Checked made = TemplateRules(context).complete(*class_); !made)
        return made.failure();
    if (!type.is_complete())
        return context.ill_formed(at, "dcl.struct.bind",
                                  "cannot bind incomplete type '{}'", type);
    auto size = tuple_size(at, type);
    if (!size)
        return size.failure();
    if (*size) {
        if (Checked checked = as_many_names(at, type, **size, names, each);
            !checked)
            return checked.failure();
        return bind_tuple(e, type, specifics, each);
    }
    return bind_members(e, *class_, specifics, names);
}

/* /5: "all of E's non-static data members shall be direct members of E or of
   the same base class of E": the class of them (none: no member at all);
   `other` when a second one has some too */
Optional<Class> StructuredBindingRules::class_of_members(Class c,
                                                         Optional<Class> &other)
{
    Optional<Class> found;
    for (Declaration d : c.members())
        if (d.as_data_member())
            found = c;
    for (BaseClass base : c.bases()) {
        Optional<Class> in_base = class_of_members(base.base, other);
        if (!in_base)
            continue;
        if (found && !(*found == *in_base))
            other = in_base;
        else
            found = in_base;
    }
    return found;
}

/* /5: "Designating the non-static data members of E as m0, m1, m2, ... (in
   declaration order), each vi is the name of an lvalue that refers to the
   member mi of e and whose type is cv Ti, where Ti is the declared type of
   that member" */
Checked
StructuredBindingRules::bind_members(Variable e, Class c,
                                     const VariableSpecifics &specifics,
                                     const ScratchFrame<BoundName> &names)
{
    Location at = e.where();
    Expression object = new (context) VariableName(at, e);
    Type type = object.type();
    ScratchFrame<DataMember> members(context.scratch);
    auto of = members_bound(at, type, c, members);
    if (!of)
        return of.failure();
    ScratchFrame<BoundName> each(context.scratch);
    if (Checked checked = as_many_names(at, type, members.size(), names, each);
        !checked)
        return checked.failure();
    if (*of && !(**of == c))
        if (Checked checked = AccessRules(context).base_accessible(at, c, **of);
            !checked)
            return checked.failure();
    ExpressionRules expressions(context);
    /* (each member's errors are its own) */
    Failures failed;
    for (uint32_t i = 0; i < each.size(); i++) {
        DataMember member = members[i];
        failed.add(AccessRules(context).accessible(each[i].where, member, c));
        Expression named =
            expressions.data_member_access(at, object, member, false);
        Type bound = named.type();
        if (member.type().as_reference())
            bound = member.type();
        declare_binding(each[i], bound, named, specifics);
    }
    if (failed)
        return failed.failed();
    return done;
}

/* /5: the members the names are bound to, and the class they are of */
Analysed<Optional<Class>>
StructuredBindingRules::members_bound(Location at, Type type, Class c,
                                      ScratchFrame<DataMember> &members)
{
    if (c.key() == ClassKey::Union)
        return context.ill_formed(at, "dcl.struct.bind",
                                  "cannot bind union type '{}'", type);
    Optional<Class> other;
    Optional<Class> of = class_of_members(c, other);
    if (other)
        return context.ill_formed(
            at, "dcl.struct.bind",
            "cannot bind class type '{}': both '{}' and '{}' have non-static "
            "data members",
            type, Type::of_class(*of), Type::of_class(*other));
    /* [expr.prim.lambda.capture]/10: a closure type's members are unnamed */
    if (of && of->is_closure())
        return context.ill_formed(at, "dcl.struct.bind",
                                  "cannot bind lambda closure type");
    if (of)
        for (Declaration d : of->members())
            if (auto member = d.as_data_member()) {
                if (auto inner = member->anonymous_class()) {
                    const char *kind = "struct";
                    if (inner->key() == ClassKey::Union)
                        kind = "union";
                    return context.ill_formed(
                        at, "dcl.struct.bind",
                        "cannot bind class type '{}' because it has an "
                        "anonymous {} member",
                        type, kind);
                }
                members.append(*member);
            }
    return of;
}

/* [ext:clang_type_traits] __builtin_structured_binding_size: how many names
   `type` binds to (none: it cannot be bound) */
Analysed<Optional<uint64_t>> StructuredBindingRules::binding_size(Location at,
                                                                  Type type)
{
    Optional<uint64_t> none;
    if (auto array = type.as_array()) {
        if (!array->has_bound() || array->is_variable())
            return none;
        return Optional<uint64_t>(array->bound());
    }
    if (auto vector = type.as_vector())
        return Optional<uint64_t>(vector->lanes());
    if (type.as_complex())
        return Optional<uint64_t>(2);
    auto class_ = type.as_class();
    if (!class_)
        return none;
    if (Checked made = TemplateRules(context).complete(*class_); !made)
        return made.failure();
    auto size = tuple_size(at, type);
    if (!size || *size)
        return size;
    if (!type.is_complete()) {
        Failed failed = context.ill_formed(
            at, "dcl.struct.bind",
            "incomplete type '{}' where a complete type is required", type);
        context.note(class_->where(), "forward declaration of '{}'", type);
        return failed;
    }
    if (class_->key() == ClassKey::Union)
        return none;
    ScratchFrame<DataMember> members(context.scratch);
    auto of = members_bound(at, type, *class_, members);
    if (!of)
        return of.failure();
    Failures failed;
    for (DataMember member : members)
        failed.add(AccessRules(context).accessible(at, member, *class_));
    if (failed)
        return failed.failed();
    return Optional<uint64_t>(members.size());
}

/* the class template `name` of namespace std, if one is declared */
Optional<Template> std_class_template(Context &context, const char *name)
{
    ReachableNames reachable(context);
    auto found = context.global_scope().find(context.name_of("std"));
    if (!found)
        return none_value;
    auto region = found->as_namespace();
    if (!region)
        return none_value;
    /* ([namespace.qual]/2: one of an inline namespace of std too) */
    auto members = QualifiedNameRules(context).lookup(
        QualifiedRegion::of_namespace(*region), context.name_of(name),
        SyntaxElement());
    if (!members || !members->first())
        return none_value;
    return members->first()->as_template();
}

/* the member `name` of the specialization of std's `trait` with
   `arguments`; none when that names no complete class with such a member */
Analysed<Optional<Declaration>> StructuredBindingRules::trait_member(
    Location at, const char *trait, const char *name,
    CheckedSpan<const TemplateArgument> arguments)
{
    Optional<Declaration> none;
    auto of = std_class_template(context, trait);
    if (!of)
        return none;
    TemplateRules templates(context);
    auto made = templates.class_specialization(*of, arguments, at);
    if (!made)
        return made.failure();
    if (Checked checked = templates.complete(*made); !checked)
        return checked.failure();
    if (!Type::of_class(*made).is_complete())
        return none;
    auto found = QualifiedNameRules(context).lookup(
        QualifiedRegion::of_class(*made), context.name_of(name),
        SyntaxElement());
    if (!found)
        return found.failure();
    return found->first();
}

/* /4: "if the qualified-id std::tuple_size<E> names a complete class type
   with a member named value, the expression std::tuple_size<E>::value shall
   be a well-formed integral constant expression" */
Analysed<Optional<uint64_t>> StructuredBindingRules::tuple_size(Location at,
                                                                Type type)
{
    Optional<uint64_t> none;
    TemplateArgument argument = TemplateArgument::of_type(type);
    auto member = trait_member(at, "tuple_size", "value", {&argument, 1});
    if (!member)
        return member.failure();
    if (!*member)
        return none;
    if ((*member)->as_type_alias() || (*member)->as_class() ||
        (*member)->as_enumeration())
        return context.ill_formed(at, "dcl.struct.bind",
                                  "unexpected type name 'value': expected "
                                  "expression");
    Optional<ConstantValue> known;
    Type read_as = Type::fundamental(context.size_type());
    if (auto enumerator = (*member)->as_enumerator()) {
        known = enumerator->value();
        read_as = enumerator->type();
    } else if (auto variable = (*member)->as_variable();
               variable && variable->type().without_reference().is_integral()) {
        Expression read = new (context)
            LvalueToRvalue(new (context) VariableName(at, *variable));
        auto value = InitializationRules(context).constant_value(read);
        if (!value)
            return value.failure();
        known = *value;
        read_as = read.type();
    }
    if (!known)
        return context.ill_formed(at, "dcl.struct.bind",
                                  "cannot bind this type; "
                                  "'std::tuple_size<{}>::value' is not a valid "
                                  "integral constant expression",
                                  type);
    common::Int128 size = context.integer_of(*known, read_as.representation());
    if (size < 0 || size >= common::Int128{UINT32_MAX})
        return context.ill_formed(at, "dcl.struct.bind",
                                  "cannot bind this type; "
                                  "'std::tuple_size<{}>::value' is not a valid "
                                  "size: {}",
                                  type, size);
    return Optional<uint64_t>(static_cast<uint64_t>(size));
}

/* /4's initializer of the i-th variable: "The unqualified-id get is looked
   up in the scope of E by class member access lookup
   ([basic.lookup.classref]), and if that finds at least one declaration
   that is a function template whose first template parameter is a non-type
   parameter, the initializer is e.get<i>().  Otherwise, the initializer is
   get<i>(e), where get is looked up in the associated namespaces
   ([basic.lookup.argdep])." */
Analysed<Expression> StructuredBindingRules::tuple_get(Expression e, uint32_t i)
{
    Location at = e.where();
    Name get = context.name_of("get");
    TemplateArgument index = context.value_argument(
        Type::fundamental(context.size_type()), ConstantValue::of(i));
    CheckedSpan<const TemplateArgument> given(&index, 1);
    ExpressionRules expressions(context);
    auto found = QualifiedNameRules(context).lookup(
        QualifiedRegion::of_class(*e.type().as_class()), get, SyntaxElement());
    if (!found)
        return found.failure();
    bool member = false;
    for (Declaration d : *found)
        if (auto t = d.as_template())
            member = member ||
                     (t->parameter_count() &&
                      t->parameter(0).kind == TemplateParameterKind::NonType);
    ScratchFrame<Expression> arguments(context.scratch);
    ScratchFrame<SyntaxElement> written(context.scratch);
    if (member)
        return expressions.member_function_call(SyntaxElement(), at, get, e,
                                                *found, arguments, written, at,
                                                none_value, given);
    arguments.append(e);
    /* ([impl.clang]: of a class that an import names, its unit's) */
    ReachableNames every_unit(context);
    return expressions.named_call(SyntaxElement(), at, get, LookupResult(),
                                  true, arguments, written, none_value, given);
}

/* /4: "Given the type Ti designated by std::tuple_element<i, E>::type and
   the type Ui designated by either Ti & or Ti &&, where Ui is an lvalue
   reference if the initializer is an lvalue and an rvalue reference
   otherwise, variables are introduced with unique names ri as follows:
   S Ui ri = initializer ;  Each vi is the name of an lvalue of type Ti that
   refers to the object bound to ri; the referenced type is Ti." */
Checked StructuredBindingRules::bind_tuple(Variable e, Type type,
                                           const VariableSpecifics &specifics,
                                           const ScratchFrame<BoundName> &names)
{
    /* (each element is its own type's) */
    Failures failed;
    for (uint32_t i = 0; i < names.size(); i++)
        failed.add(bind_tuple_element(e, type, specifics, names[i], i));
    if (failed)
        return failed.failed();
    return done;
}

/* /4: the name bound to element `i` of the tuple-like `e` */
Checked
StructuredBindingRules::bind_tuple_element(Variable e, Type type,
                                           const VariableSpecifics &specifics,
                                           BoundName name, uint32_t i)
{
    Location at = name.where;
    /* (converted to the type of its parameter) */
    Type index = Type::fundamental(context.size_type());
    if (auto trait = std_class_template(context, "tuple_element");
        trait && trait->parameter_count() &&
        trait->parameter(0).kind == TemplateParameterKind::NonType)
        if (Type declared = context.value_type(trait->parameter(0));
            declared.is_integral())
            index = declared;
    std::array<TemplateArgument, 2> arguments = {
        context.value_argument(index, ConstantValue::of(i)),
        TemplateArgument::of_type(type)};
    auto member = trait_member(at, "tuple_element", "type",
                               {arguments.data(), arguments.size()});
    if (!member)
        return member.failure();
    Optional<Type> element;
    if (*member)
        element = (*member)->as_type_alias();
    if (!element)
        return context.ill_formed(at, "dcl.struct.bind",
                                  "cannot bind type '{}': "
                                  "std::tuple_element<{}, {}>::type does "
                                  "not name a type",
                                  type, common::Int128{i}, type);
    /* /4: "e is an lvalue if the type of the entity e is an lvalue
       reference and an xvalue otherwise." */
    Expression object = new (context) VariableName(at, e);
    auto reference = e.type().as_reference();
    if (!reference || !reference->is_lvalue())
        object = new (context) XvalueOf(object);
    auto initializer = tuple_get(object, i);
    if (!initializer)
        return initializer.failure();
    /* ([impl.clang], CWG3135: a prvalue initializes a variable of type Ti) */
    Type held = *element;
    if (!initializer->is_prvalue())
        held = context.reference_to(*element, initializer->is_lvalue());
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Variable, .place = at});
    auto value = initialization.copy_initialize(held, *initializer);
    if (!value)
        return value.failure();
    Variable r = unnamed_variable(at, held, specifics);
    context.initialize_variable(r, *value);
    declare_binding(name, *element, new (context) VariableName(at, r),
                    specifics);
    return done;
}

} // namespace cplusplus::sema

} // extern "C++"
