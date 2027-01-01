/*
 * enum-specifier.cpp: [dcl.enum] Enumeration declarations.
 *
 *     enum-specifier:
 *         enum-head { enumerator-list_opt }
 *         enum-head { enumerator-list , }
 *     enum-head:
 *         enum-key attribute-specifier-seq_opt enum-head-name_opt enum-base_opt
 *     opaque-enum-declaration:
 *         enum-key attribute-specifier-seq_opt enum-head-name enum-base_opt ;
 *     enum-key:
 *         enum
 *         enum class
 *         enum struct
 *
 * [dcl.enum]/2: "The enumeration type declared with an enum-key of only
 * enum is an unscoped enumeration, and its enumerators are unscoped
 * enumerators.  The enum-keys enum class and enum struct are semantically
 * equivalent; an enumeration type declared with one of these is a scoped
 * enumeration, and its enumerators are scoped enumerators."
 */
module;

#include <algorithm>
#include <array>
#include <ranges>
#include <stdint.h>
#include <stdio.h>

module cplusplus;

import :internal;
import :rules_template;
import :rules_class;
import :rules_declaration;
import :rules_overload;
import :context;
import :rules_expression;
import :rules_conversion;
import :rules_initialization;
import :rules_basic;

extern "C++" {

namespace cplusplus::sema
{

/* a negative number */
static bool is_negative(Context &context, EnumeratorValue v)
{
    return context.is_signed(v.type) && context.integer_of(v.value, v.type) < 0;
}

/* `v` is a value of `type` ([basic.fundamental]/4: one of its range) */
static bool representable(Context &context, EnumeratorValue v,
                          FundamentalType type)
{
    ConstantValue made = context.converted_value(v.value, v.type, type).value;
    return context.same_number(v.value, v.type, made, type);
}

/* [dcl.enum]/5: "Otherwise the type of the enumerator is the same as that
   of the preceding enumerator unless the incremented value is not
   representable in that type, in which case the type is an unspecified
   integral type sufficient to contain the incremented value": the next
   wider of short, int, long and long long, or of their unsigned types, of
   the same signedness ([impl.clang]) */
static Optional<FundamentalType> wider_type(Context &context,
                                            FundamentalType type)
{
    static constexpr std::array signed_types = {
        FundamentalType::ShortInt,
        FundamentalType::Int,
        FundamentalType::LongInt,
        FundamentalType::LongLongInt,
    };
    static constexpr std::array unsigned_types = {
        FundamentalType::UnsignedShortInt,
        FundamentalType::UnsignedInt,
        FundamentalType::UnsignedLongInt,
        FundamentalType::UnsignedLongLongInt,
    };
    unsigned width = context.width(type);
    bool is_signed = context.is_signed(type);
    for (auto [signed_type, unsigned_type] :
         std::views::zip(signed_types, unsigned_types)) {
        FundamentalType candidate = unsigned_type;
        if (is_signed)
            candidate = signed_type;
        if (context.width(candidate) > width)
            return candidate;
    }
    return none_value;
}

/*
 * [dcl.enum]/2, /5, /7: one enum-specifier's enumerator-list while it is
 * analysed, on the stack of the rule that reads it: the fixed underlying
 * type if there is one, the previous enumerator, and the bits the values
 * declared so far need ([dcl.enum]/7, /8), gathered as each is declared.
 * Each declare() publishes one enumerator ([basic.scope.pdecl]/3: visible
 * to the next one's initializer, of its type before the closing brace,
 * /5); finish(), only after the whole list, completes the enumeration.
 */
class EnumerationDefinition
{
  public:
    /* `names`: where the initializers look names up, when that is not
       where the enumerators are declared (a definition outside a class
       template: its own template-parameters) */
    EnumerationDefinition(Context &context, Enumeration enumeration,
                          Optional<Scope> names = none_value)
        : context(context), enumeration(enumeration), names(names)
    {
        if (enumeration.has_fixed_underlying_type())
            fixed = enumeration.underlying_type();
    }
    EnumerationDefinition(const EnumerationDefinition &) = delete;
    EnumerationDefinition &operator=(const EnumerationDefinition &) = delete;
    /* [dcl.enum]/2: the enumerators in order, each after the one before */
    Checked declare_all(const ScratchFrame<SyntaxElement> &written)
    {
        /* ([impl.clang]: the enumerators after an ill-formed one are
           declared too) */
        for (SyntaxElement d : written)
            if (Checked declared = declare(d); !declared && !goes_on(declared))
                return declared.failure();
        return done;
    }
    bool goes_on(const Checked &failed) const
    {
        return failed.failure().why == Failure::Diagnosed &&
               !context.is_trapping();
    }
    Checked declare(SyntaxElement written);
    /* the enumerator `name`, of the initializer analysed, if one, which
       starts at `at` */
    Analysed<Enumerator> declare(Location id, Name name,
                                 Optional<Expression> initializer, Location at);
    void finish();

  private:
    /* [ext:gnu_attributes] packed: "the smallest integral type" that holds
       its values is the underlying one */
    bool is_packed() const;
    /* [impl.clang]: int is the underlying type of one without a
       fixed one in Microsoft's ABI, also of a packed one */
    bool is_microsoft_int() const
    {
        return !fixed && context.microsoft_layout();
    }
    Analysed<EnumeratorValue> initialized(Expression analysed,
                                          Location initializer) const;
    Analysed<EnumeratorValue> increment(Location id,
                                        EnumeratorValue before) const;
    void publish(Location at, Name name, const EnumeratorValue &value);
    /* the bits the values need: of a non-negative value its active bits,
       of a negative one its bits as a signed number */
    void measure(EnumeratorValue v)
    {
        auto number =
            static_cast<common::UInt128>(context.integer_of(v.value, v.type));
        bool negative = is_negative(context, v);
        if (negative)
            number = ~number;
        unsigned bits = 0;
        for (; number; number >>= 1)
            bits++;
        if (negative)
            negative_bits = std::max(negative_bits, bits + 1);
        else
            positive_bits = std::max(positive_bits, bits);
    }

    Context &context;
    Enumeration enumeration;
    Optional<Scope> names;
    Optional<FundamentalType> fixed;
    Optional<EnumeratorValue> previous;
    /* the last value depends on the template's arguments */
    bool dependent = false;
    unsigned positive_bits = 0, negative_bits = 0;
};

static constexpr const char *different_underlying =
    "enumeration redeclared with different underlying type '{}' (was '{}')";

Analysed<Type> EnumerationRules::enum_specifier(EnumSpecifier written)
{
    syntax::EnumHeadParts head = syntax::enum_head_parts(written);
    /* [dcl.enum]/2: a definition of an enumeration declared before, by its
       qualified name */
    Analysed<Enumeration> declared = Failed{Failure::Diagnosed};
    if (head.qualified) {
        declared = member_enumeration_definition(written);
        if (!declared)
            return declared.failure();
        return Type::of_enumeration(*declared);
    }
    declared = enumeration_head(head, true);
    if (!declared)
        return declared.failure();
    Enumeration e = *declared;
    if (Checked listed = EnumeratorRules(context).enumerator_list(written, e);
        !listed)
        return listed.failure();
    return Type::of_enumeration(e);
}

/* `e`'s definition: the enumerator-list of `written` */
Checked EnumeratorRules::enumerator_list(EnumSpecifier written, Enumeration e)
{
    EnumerationDefinition definition(context, e);
    ScratchFrame<SyntaxElement> definitions(context.scratch);
    syntax::enumerator_definitions(written, &definitions);
    /* [dcl.enum]/11: "Each scoped enumerator is declared in the scope of
       the enumeration", entered for its enumerator-list; an unscoped one
       in the scope containing the enum-specifier */
    Checked listed = done;
    if (e.is_scoped()) {
        EnteredScope region(context, e.members());
        listed = definition.declare_all(definitions);
    } else {
        listed = definition.declare_all(definitions);
    }
    if (!listed)
        return listed.failure();
    definition.finish();
    return done;
}

/* [dcl.enum]/2, [temp.mem.enum]/1: an enumeration defined outside the
   class or namespace that declares it, in that region; a class template's
   with its own heads */
Analysed<Enumeration>
EnumerationRules::member_enumeration_definition(EnumSpecifier written)
{
    syntax::EnumHeadParts head = syntax::enum_head_parts(written);
    if (!head.qualified || head.attributes)
        return context.not_yet(written, "temp.mem.enum",
                               "this template-declaration of an enumeration");
    EnumHeadName qualified(head.name);
    Name name = context.name(qualified.identifier());
    Restore<Optional<Declaration>> member(context.nesting.member_defined,
                                          context.nesting.member_defined);
    auto region = TemplateDeclarationRules(rules, place)
                      .member_region(qualified.nested_name_specifier());
    if (!region)
        return region.failure();
    Scope members = region->members();
    /* [temp.pre]/2: an enumeration is no template: each head is that of a
       class template around it (clang's words) */
    uint32_t heads = 0;
    for (auto around = place.heads; around; around = around->outer)
        heads++;
    if (heads > TemplateRules::heads_around(members))
        return context.ill_formed(head.key, "temp.pre",
                                  "enumeration cannot be a template");
    if (Checked counted = SpecializationRules(rules, place)
                              .template_headers(members, false, head.name);
        !counted)
        return counted.failure();
    /* [namespace.def]/7: of the one namespace of the inline namespace set
       that declares it */
    if (region->kind() != QualifiedRegion::Kind::Class) {
        ScratchFrame<Scope> declaring(context.scratch);
        NameLookup(context).declaring(members, name, declaring);
        if (declaring.size() == 1)
            members = declaring[0];
    }
    /* [dcl.meaning]/1: in a namespace enclosing the one declaring it */
    Scope here = context.scope().outside_template_parameters();
    if (here.kind() != ScopeKind::Namespace || !here.encloses(members))
        return context.ill_formed(qualified.identifier(), "dcl.enum",
                                  "cannot define enumeration '{}' here: its "
                                  "namespace or class is not enclosed",
                                  name);
    Optional<Enumeration> found;
    if (auto entry = members.introduction(name);
        entry && entry->kind() != DeclarationKind::Using)
        found = entry->as_enumeration();
    /* [impl.clang] a using-declaration's enumeration, defined where it is a
       member */
    if (!found && region->kind() != QualifiedRegion::Kind::Class)
        for (Declaration d : context.lookup_in(members, name))
            if (auto used = d.as_enumeration()) {
                found = used;
                members = d.scope();
            }
    if (!found)
        return context.ill_formed(qualified.identifier(), "temp.mem.enum",
                                  "no enum named '{}'", name);
    rules.qualified_in_own_namespace(qualified.identifier(), region->members());
    Enumeration e = *found;
    if (Declaration(e).is_defined())
        return context.ill_formed(qualified.identifier(), "basic.def.odr",
                                  "redefinition of '{}'", name);
    context.used_by.region = members;
    EnteredScope in_class(context, members);
    Optional<Type> dependent;
    Analysed<FundamentalType> fixed = [&] {
        EnteredScope in_head(
            context,
            TemplateDeclarationRules(rules, place).head_scope(members));
        return enum_base(head.base, head.scoped, dependent);
    }();
    if (!fixed)
        return fixed.failure();
    if (Checked same = redeclares(head, *fixed, dependent, e, true); !same)
        return same.failure();
    Scope listed = members;
    if (e.is_scoped())
        listed = e.members();
    ScratchFrame<SyntaxElement> definitions(context.scratch);
    syntax::enumerator_definitions(written, &definitions);
    {
        EnteredScope list(context, listed);
        EnumerationDefinition definition(
            context, e,
            TemplateDeclarationRules(rules, place).head_scope(listed));
        if (Checked declared = definition.declare_all(definitions); !declared)
            return declared.failure();
        definition.finish();
    }
    /* [impl.clang] finds a namespace's unscoped enumerators where the
       definition is written, too */
    if (region->kind() != QualifiedRegion::Kind::Class && !e.is_scoped() &&
        !(here == members)) {
        EnteredScope around(context, here);
        for (Enumerator enumerator : e.enumerators())
            context.declare_using(Declaration(enumerator).where(), enumerator);
    }
    /* [class.access]: the enumerators of a member enumeration have its
       access */
    if (!e.is_scoped() && region->kind() == QualifiedRegion::Kind::Class)
        for (Enumerator enumerator : e.enumerators())
            context.member_accessed(enumerator, Declaration(e).member_access(),
                                    Declaration(e).access_written());
    return e;
}

/* [temp.inst]/3: the enumeration that `pattern` declares with the template's
   arguments, its enumerators apart */
Analysed<Enumeration>
EnumeratorRules::instantiated_head(Substitution &substitution,
                                   Enumeration pattern)
{
    auto underlying = [&](Type base,
                          Location where) -> Analysed<FundamentalType> {
        auto substituted = substitution.type(base);
        if (!substituted)
            return substituted.failure();
        if (!*substituted) {
            Failed failed = context.ill_formed(pattern.where(), "temp.inst",
                                               "an enum-base invalid with the "
                                               "template's arguments");
            if (context.is_trapping())
                return failed;
            /* ([impl.clang]: it goes on, for the errors of the rest) */
            return FundamentalType::Int;
        }
        return underlying_of(context.unqualified(**substituted), where);
    };
    FundamentalType fixed = FundamentalType::None;
    if (pattern.has_fixed_underlying_type())
        fixed = pattern.underlying_type();
    FundamentalType promotion = pattern.promotion_type();
    if (auto base = pattern.dependent_base()) {
        auto found = underlying(*base, pattern.base_where());
        if (!found)
            return found.failure();
        fixed = *found;
        promotion = ConversionRules(context).promoted(fixed);
    }
    /* [dcl.enum]/3: each declaration against the definition, as clang does,
       or the first one */
    Type first = Type::fundamental(fixed);
    Enumeration::RedeclaredBase definition{.type = first,
                                           .where = pattern.where()};
    bool defined_later = false;
    for (uint32_t i = 0; auto again = pattern.redeclared_base(i); i++) {
        if (!again->defines)
            continue;
        definition = *again;
        defined_later = true;
        auto found = underlying(again->type, again->where);
        if (!found)
            return found.failure();
        if (*found != fixed)
            context.ill_formed(again->where, "dcl.enum", different_underlying,
                               Type::fundamental(*found), first);
        definition.type = Type::fundamental(*found);
    }
    for (uint32_t i = 0; auto again = pattern.redeclared_base(i); i++) {
        if (again->defines)
            continue;
        auto found = underlying(again->type, again->where);
        if (!found)
            return found.failure();
        Type other = Type::fundamental(*found);
        if (other == definition.type)
            continue;
        if (defined_later)
            context.ill_formed(definition.where, "dcl.enum",
                               different_underlying, definition.type, other);
        else
            context.ill_formed(again->where, "dcl.enum", different_underlying,
                               other, definition.type);
    }
    Enumeration made = context.declare_enumeration(
        pattern.where(), pattern.name(), pattern.is_scoped(), fixed, promotion);
    context.instantiated_from(made, pattern);
    return made;
}

/* ... of a member of a class, in whose region the unscoped enumerators are
   too */
Checked EnumeratorRules::instantiated_enumeration(Substitution &substitution,
                                                  Enumeration pattern)
{
    auto head = instantiated_head(substitution, pattern);
    if (!head)
        return head.failure();
    Enumeration made = *head;
    Declaration member = pattern;
    context.member_accessed(made, member.member_access(),
                            member.access_written());
    /* [temp.inst]/3: an unscoped member enumeration's definition with the
       class, a scoped one's where it is needed.  The definition may follow
       members that are declared first: it is made where its first
       enumerator is */
    if (!member.is_defined() || made.is_scoped() ||
        !(pattern.enumerators().begin() == pattern.enumerators().end()))
        return done;
    return instantiated_enumerators(substitution, made, pattern);
}

Checked EnumeratorRules::instantiated_enumerators(Substitution &substitution,
                                                  Enumeration made,
                                                  Enumeration pattern)
{
    Declaration member = pattern;
    EnumerationDefinition definition(context, made);
    Scope region = context.scope();
    if (made.is_scoped())
        region = made.members();
    EnteredScope list(context, region);
    uint32_t errors = context.errors();
    for (Enumerator from : pattern.enumerators()) {
        Optional<Expression> initializer;
        Location at = from.where();
        if (auto written = from.initializer()) {
            at = written->where();
            auto value = substitution.expression(*written);
            if (!value)
                return value.failure();
            initializer = *value;
        }
        auto declared =
            definition.declare(from.where(), from.name(), initializer, at);
        if (!declared)
            return declared.failure();
        if (!made.is_scoped())
            context.member_accessed(*declared, member.member_access(),
                                    member.access_written());
        context.instantiated_from(*declared, from);
        /* [basic.scope.pdecl]/3: a later one of a local enumeration may name
           it */
        if (made.scope().is_block())
            substitution.rename(from, *declared);
    }
    definition.finish();
    /* (whose instantiation is then named) */
    if (context.errors() != errors)
        return Failed{Failure::Diagnosed};
    return done;
}

/*
 *     enumerator-definition:
 *         enumerator
 *         enumerator = constant-expression
 *     enumerator:
 *         identifier attribute-specifier-seq_opt
 *
 * [basic.scope.pdecl]/3: "The point of declaration for an enumerator is
 * immediately after its enumerator-definition"
 */
Checked EnumerationDefinition::declare(SyntaxElement written)
{
    SyntaxElement id = written;
    SyntaxElement initializer;
    if (!written.is_token() && EnumeratorWithValue::accepts(written.kind())) {
        auto valued = EnumeratorWithValue(written).valued();
        id = valued.enumerator();
        initializer = valued.value();
    }
    /* [dcl.enum]/2: "The optional attribute-specifier-seq in an
       enumerator appertains to that enumerator" */
    AttributeEffects effects;
    if (!id.is_token()) {
        cplusplus::Enumerator with(id);
        if (Checked checked =
                attributes(context, with.attribute_specifier_seq(),
                           AttributeSubject::Enumerator, effects);
            !checked)
            return checked;
        id = with.identifier();
    }
    Optional<Expression> value;
    Location at = context.location(id);
    if (initializer) {
        at = context.location(initializer);
        EnteredScope looked_up(context, names.value_or(context.scope()));
        auto analysed = ExpressionRules(context).expression(initializer);
        Checked known = done;
        if (!analysed)
            known = analysed.failure();
        else
            known = expanded(context, *analysed, analysed->where(),
                             "enumerator value");
        /* ([impl.clang]: one of an ill-formed value is as one without) */
        if (known)
            value = *analysed;
        else if (!goes_on(known))
            return known.failure();
    }
    auto declared = declare(context.location(id), context.name(id), value, at);
    if (!declared)
        return declared.failure();
    if (effects.symbol.advice.any())
        declared->add_symbol_attributes(context, effects.symbol);
    return done;
}

Analysed<Enumerator>
EnumerationDefinition::declare(Location id, Name name,
                               Optional<Expression> initializer, Location at)
{
    EnumeratorValue value;
    if (fixed)
        value.type = *fixed;
    if (initializer)
        dependent = initializer->is_type_dependent() ||
                    initializer->is_value_dependent();
    if (initializer && !dependent) {
        auto found = initialized(*initializer, at);
        if (!found && !goes_on(found.failure()))
            return found.failure();
        if (!found)
            return declare(id, name, none_value, at);
        value = *found;
    } else if (previous && !dependent) {
        /* [dcl.enum]/2: "An enumerator-definition without an initializer
           gives the enumerator the value obtained by increasing the value
           of the previous enumerator by one" */
        auto incremented = increment(context.location(id), *previous);
        if (!incremented)
            return incremented.failure();
        value = *incremented;
    }
    /* ([impl.clang]: Microsoft's enumerations are int, whatever the value) */
    if (is_microsoft_int() && !value.dependent) {
        constexpr FundamentalType int_ = FundamentalType::Int;
        value.value =
            context.converted_value(value.value, value.type, int_).value;
        value.type = int_;
    }
    /* [basic.scope.declarative]/4: no other declaration of the name in
       the scope it is declared in (clang: "redefinition of enumerator"
       of another enumerator) */
    /* ([basic.scope.hiding]/2: it hides a class's or enumeration's) */
    if (auto earlier = context.scope().find(name);
        earlier && !earlier->as_class() && !earlier->as_enumeration()) {
        if (earlier->as_enumerator())
            return context.ill_formed(id, "basic.scope.declarative",
                                      "redefinition of enumerator '{}'", name);
        return context.ill_formed(id, "basic.scope.declarative",
                                  "redefinition of '{}' as different kind "
                                  "of symbol",
                                  name);
    }
    redeclared_parameter(context, context.location(id), name);
    Enumerator declared = context.declare_enumerator(id, name, enumeration,
                                                     value.type, value.value);
    previous = value;
    if (!dependent)
        measure(value);
    if (enumeration.is_pattern() || dependent)
        context.pattern_enumerator(declared, initializer, dependent,
                                   fixed.has_value());
    return declared;
}

/* [dcl.enum]/2: the previous enumerator's value increased by one, of the
   type /5 gives it: the previous one's, or wider; [impl.clang] past the
   widest, a warning and the value wrapped in the previous type */
Analysed<EnumeratorValue>
EnumerationDefinition::increment(Location id, EnumeratorValue before) const
{
    /* [temp.dep.constexpr]: known at instantiation */
    if (before.dependent)
        return EnumeratorValue{.type = before.type, .dependent = true};
    /* the number one past it, in the widest type of its signedness */
    bool is_signed = context.is_signed(before.type);
    FundamentalType widest = FundamentalType::UnsignedInt128;
    if (is_signed)
        widest = FundamentalType::Int128;
    auto last = static_cast<common::UInt128>(
        context.integer_of(before.value, before.type));
    EnumeratorValue next{.value = ConstantValue::of_bits(last + 1),
                         .type = widest};
    /* (past 128 bits) */
    bool beyond = last == ~common::UInt128{0} >> static_cast<int>(is_signed);
    if (is_signed && last == ~common::UInt128{0})
        beyond = false;
    auto in = [&](FundamentalType type) {
        return EnumeratorValue{
            .value = context.converted_value(next.value, widest, type).value,
            .type = type};
    };
    /* (one past the widest type: no value of the model holds it) */
    const char *past = "340282366920938463463374607431768211456";
    if (is_signed)
        past = "170141183460469231731687303715884105728";
    if (fixed) {
        if (beyond)
            return context.ill_formed(id, "dcl.enum",
                                      "enumerator value {} is not "
                                      "representable in the underlying type "
                                      "'{}'",
                                      past, Type::fundamental(*fixed));
        if (!representable(context, next, *fixed))
            return context.ill_formed(id, "dcl.enum",
                                      "enumerator value {} is not "
                                      "representable in the underlying type "
                                      "'{}'",
                                      context.shown_integer(next.value, widest),
                                      Type::fundamental(*fixed));
        return in(*fixed);
    }
    if (!beyond && representable(context, next, before.type))
        return in(before.type);
    if (auto wider = wider_type(context, before.type))
        return in(*wider);
    /* [impl.clang] -Wenum-too-large: in the previous type, wrapped */
    const char *message = "incremented enumerator value {} is not "
                          "representable in the largest integer type";
    if (beyond)
        context.extension_warning(id, "enum-too-large", message, past);
    else
        context.extension_warning(id, "enum-too-large", message,
                                  context.shown_integer(next.value, widest));
    return in(before.type);
}

/* [impl.clang]: the integer `prvalue`, no constant expression, folds to all
   the same */
static Optional<ConstantValue> folded_integer(Context &context,
                                              Expression prvalue)
{
    Evaluator folding(context, EvaluationPurpose::StaticData);
    EvaluationResult folded = folding.evaluate_condition(prvalue);
    if (folded.status != EvaluationStatus::Value)
        return none_value;
    return folded.value;
}

/* [dcl.enum]/5: "If the underlying type is fixed, ... the
   constant-expression in the enumerator-definition shall be a converted
   constant expression of the underlying type.  If the underlying type is
   not fixed, the type of each enumerator prior to the closing brace is
   determined as follows: If an initializer is specified for an
   enumerator, the constant-expression shall be an integral constant
   expression ([expr.const]).  If the expression has unscoped enumeration
   type, the enumerator has the underlying type of that enumeration type,
   otherwise it has the same type as the expression." */
Analysed<EnumeratorValue>
EnumerationDefinition::initialized(Expression analysed,
                                   Location initializer) const
{
    Expression prvalue = analysed;
    /* (of a class, by a conversion function) */
    if (analysed.type().as_class() && fixed) {
        auto called = InitializationRules(context).conversion_result(
            Type::fundamental(*fixed), analysed);
        if (!called)
            return called.failure();
        prvalue = *called;
    } else if (analysed.type().as_class()) {
        auto found = UserConversionRules(context, false).to_integral(analysed);
        if (!found)
            return found.failure();
        if (found->several)
            return context.ill_formed(initializer, "conv",
                                      "ambiguous conversion from type '{}' to "
                                      "an integral or unscoped enumeration "
                                      "type",
                                      analysed.type());
        if (found->explicit_)
            return context.ill_formed(initializer, "conv",
                                      "integral constant expression requires "
                                      "explicit conversion from '{}' to '{}'",
                                      analysed.type(), *found->explicit_);
        if (!found->value)
            return context.ill_formed(initializer, "expr.const",
                                      "integral constant expression must "
                                      "have integral or unscoped enumeration "
                                      "type, not '{}'",
                                      analysed.type());
        prvalue = *found->value;
    }
    if (!prvalue.is_prvalue() && !prvalue.type().as_array())
        prvalue = new (context) LvalueToRvalue{prvalue};
    Type type = context.unqualified(prvalue.type());
    /* [expr.const]/10: an integral constant expression is "of integral or
       unscoped enumeration type" (a converted constant expression of an
       integral type allows no other source but those either,
       [expr.const]/10's conversions) */
    if (!type.is_integral() && !type.is_unscoped_enumeration()) {
        if (!fixed)
            return context.ill_formed(initializer, "expr.const",
                                      "integral constant expression must "
                                      "have integral or unscoped enumeration "
                                      "type, not '{}'",
                                      prvalue.type());
        /* [expr.const]/10: a converted constant expression allows neither
           (clang's words of each) */
        if (type.is_floating_point())
            return context.ill_formed(initializer, "expr.const",
                                      "conversion from '{}' to '{}' is not "
                                      "allowed in a converted constant "
                                      "expression",
                                      prvalue.type(),
                                      Type::fundamental(*fixed));
        return context.ill_formed(initializer, "expr.const",
                                  "value of type '{}' is not implicitly "
                                  "convertible to '{}'",
                                  prvalue.type(), Type::fundamental(*fixed));
    }
    InitializationRules initialization(context);
    ConstantExpressionRules(context).constant_evaluated(prvalue);
    auto constant = initialization.constant_value(prvalue);
    if (!constant)
        return constant.failure();
    Optional<ConstantValue> known = *constant;
    /* (with -pedantic a warning) */
    if (!known && !fixed)
        known = folded_integer(context, prvalue);
    if (!known) {
        Failed failed = context.ill_formed(initializer, "expr.const",
                                           "enumerator value is not a "
                                           "constant expression");
        initialization.explain_not_constant(prvalue, type);
        return failed;
    }
    EnumeratorValue value{.value = *known, .type = type.representation()};
    if (type.fundamental_type() == FundamentalType::BitPreciseInt ||
        type.fundamental_type() == FundamentalType::UnsignedBitPreciseInt)
        return context.not_yet(initializer, "dcl.enum",
                               "an enumerator of a _BitInt type");
    if (!fixed)
        return value;
    /* [expr.const]/10: "integral conversions other than narrowing
       conversions" ([dcl.init.list]/7.4: a value that does not fit) */
    if (!representable(context, value, *fixed)) {
        /* (clang says both of an instantiation's) */
        if (context.instantiating &&
            context.width(*fixed) < context.width(value.type))
            context.warning(
                initializer, "constant-conversion",
                "implicit conversion from '{}' to '{}' changes value from {} "
                "to {}",
                type, Type::fundamental(*fixed),
                context.shown_integer(value.value, value.type),
                context.shown_integer(
                    context.converted_value(value.value, value.type, *fixed)
                        .value,
                    *fixed));
        return context.ill_formed(
            initializer, "dcl.init.list",
            "enumerator value evaluates to {}, which cannot be narrowed to "
            "type '{}'",
            context.shown_integer(value.value, value.type),
            Type::fundamental(*fixed));
    }
    OperationValue converted =
        context.converted_value(value.value, value.type, *fixed);
    return EnumeratorValue{.value = converted.value, .type = *fixed};
}

bool EnumerationDefinition::is_packed() const
{
    if (context.short_enumerations() || enumeration.symbol_attributes().packed)
        return true;
    auto from = Declaration(enumeration).instantiated_from();
    return from && from->symbol_attributes().packed;
}

/* [dcl.enum]/7: "For an enumeration whose underlying type is not fixed,
   the underlying type is an integral type that can represent all the
   enumerator values defined in the enumeration.  If no integral type can
   represent all the enumerator values, the enumeration is ill-formed.  It
   is implementation-defined which integral type is used as the underlying
   type except that the underlying type shall not be larger than int unless
   the value of an enumerator cannot fit in an int or unsigned int.  If the
   enumerator-list is empty, the underlying type is as if the enumeration
   had a single enumerator with value 0."  The type and the one it promotes
   to ([conv.prom]/3) are clang's ([impl.clang]): of no negative value an
   unsigned type, promoting to the signed one of its width when that holds
   every value */
void EnumerationDefinition::finish()
{
    /* [temp.dep.type]/9.2: known in an instantiation */
    if (enumeration.is_dependent() && !enumeration.dependent_base()) {
        context.define_enumeration(
            enumeration,
            EnumerationCompletion::inferred(FundamentalType::None,
                                            FundamentalType::None, 1, false));
        return;
    }
    if (fixed) {
        context.define_enumeration(
            enumeration,
            EnumerationCompletion::fixed(*fixed, enumeration.promotion_type()));
        return;
    }
    unsigned int_width = context.width(FundamentalType::Int);
    unsigned long_width = context.width(FundamentalType::LongInt);
    unsigned long_long_width = context.width(FundamentalType::LongLongInt);
    FundamentalType underlying = FundamentalType::Int;
    FundamentalType promotion = FundamentalType::Int;
    unsigned char_width = context.width(FundamentalType::SignedChar);
    unsigned short_width = context.width(FundamentalType::ShortInt);
    bool packed = is_packed();
    if (is_microsoft_int()) {
        /* (both are int) */
    } else if (packed && negative_bits && negative_bits <= char_width &&
               positive_bits < char_width) {
        underlying = FundamentalType::SignedChar;
    } else if (packed && negative_bits && negative_bits <= short_width &&
               positive_bits < short_width) {
        underlying = FundamentalType::ShortInt;
    } else if (packed && !negative_bits && positive_bits <= char_width) {
        underlying = FundamentalType::UnsignedChar;
    } else if (packed && !negative_bits && positive_bits <= short_width) {
        underlying = FundamentalType::UnsignedShortInt;
    } else if (negative_bits) {
        if (negative_bits <= int_width && positive_bits < int_width)
            underlying = FundamentalType::Int;
        else if (negative_bits <= long_width && positive_bits < long_width)
            underlying = FundamentalType::LongInt;
        else if (negative_bits <= long_long_width &&
                 positive_bits < long_long_width)
            underlying = FundamentalType::LongLongInt;
        else {
            /* [dcl.enum]/7: "If no integral type can represent all the
               enumerator values, the enumeration is ill-formed." (clang:
               -Wenum-too-large, and long long) */
            context.extension_warning(
                enumeration.where(), "enum-too-large",
                "enumeration values exceed range of largest "
                "integer");
            underlying = FundamentalType::LongLongInt;
        }
        promotion = underlying;
    } else if (positive_bits <= int_width) {
        underlying = FundamentalType::UnsignedInt;
        promotion = FundamentalType::Int;
        if (positive_bits == int_width)
            promotion = FundamentalType::UnsignedInt;
    } else if (positive_bits <= long_width) {
        underlying = FundamentalType::UnsignedLongInt;
        promotion = FundamentalType::LongInt;
        if (positive_bits == long_width)
            promotion = FundamentalType::UnsignedLongInt;
    } else {
        /* (a value of a 128-bit initializer: truncated, as clang's) */
        if (positive_bits > long_long_width) {
            context.extension_warning(
                enumeration.where(), "enum-too-large",
                "enumeration values exceed range of largest "
                "integer");
            positive_bits = long_long_width;
        }
        underlying = FundamentalType::UnsignedLongLongInt;
        promotion = FundamentalType::LongLongInt;
        if (positive_bits == long_long_width)
            promotion = FundamentalType::UnsignedLongLongInt;
    }
    /* [dcl.enum]/8: M, of a signed type when a value is negative (an
       empty list as if of one enumerator of value 0) */
    unsigned value_bits = std::max(positive_bits, 1u);
    if (negative_bits)
        value_bits = std::max(negative_bits, positive_bits + 1);
    context.define_enumeration(
        enumeration,
        EnumerationCompletion::inferred(underlying, promotion, value_bits,
                                        negative_bits != 0));
}

/*
 *     enum-base:
 *         : type-specifier-seq
 *
 * [dcl.enum]/2: "The type-specifier-seq of an enum-base shall name an
 * integral type; any cv-qualification is ignored."  /5: "Each enumeration
 * also has an underlying type.  The underlying type can be explicitly
 * specified using an enum-base.  For a scoped enumeration type, the
 * underlying type is int if it is not explicitly specified.  In both of
 * these cases, the underlying type is said to be fixed."
 */
Analysed<FundamentalType> EnumerationRules::enum_base(SyntaxElement base,
                                                      bool scoped,
                                                      Optional<Type> &dependent)
{
    if (!base) {
        if (scoped)
            return FundamentalType::Int;
        return FundamentalType::None;
    }

    auto type =
        rules.decl_specifier_seq(EnumBase(base).type_specifier_seq(), false,
                                 none_value, {.needs_typename = true});
    /* ([impl.clang]: int in place of an ill-formed one, for the errors of
       the enumerators) */
    if (!type && !context.is_trapping() &&
        type.failure().why == Failure::Diagnosed)
        return FundamentalType::Int;
    if (!type)
        return type.failure();
    if (Checked checked =
            expanded(context, *type,
                     context.location(EnumBase(base).type_specifier_seq()),
                     "fixed underlying type");
        !checked)
        return checked.failure();
    Type named = type->unqualified();
    if (named.is_dependent()) {
        dependent = named;
        return FundamentalType::LongLongInt;
    }
    return EnumeratorRules(context).underlying_of(
        named, context.location(EnumBase(base).type_specifier_seq()));
}

/* [dcl.enum]/2: the underlying type `named`, an enum-base written or
   substituted, at `at` */
Analysed<FundamentalType> EnumeratorRules::underlying_of(Type named,
                                                         Location at)
{
    /* [ext:clang_atomic]: clang ignores the _Atomic of an enum-base, with
       its warning that is an error unless disabled */
    if (auto atomic = named.as_atomic()) {
        if (Checked ignored = context.extension_error(
                at, "underlying-atomic-qualifier-ignored",
                "'_Atomic' qualifier ignored; operations involving the "
                "enumeration type will be non-atomic");
            !ignored && context.is_trapping())
            return ignored.failure();
        named = atomic->value();
    }
    if (!named.is_integral())
        return context.ill_formed(at, "dcl.enum",
                                  "non-integral type '{}' is an invalid "
                                  "underlying type",
                                  named);
    switch (named.fundamental_type()) {
    case FundamentalType::BitPreciseInt:
    case FundamentalType::UnsignedBitPreciseInt:
        return context.not_yet(at, "dcl.enum", "a _BitInt underlying type");
    default:
        return named.fundamental_type();
    }
}

/* [dcl.enum]/3: whether `head`, with the underlying type `fixed` or
   `dependent`, declares `earlier` again */
Checked EnumerationRules::redeclares(const syntax::EnumHeadParts &head,
                                     FundamentalType fixed,
                                     Optional<Type> dependent,
                                     Enumeration earlier, bool defining)
{
    /* [dcl.enum]/3: "A scoped enumeration shall not be later redeclared
       as unscoped or with a different underlying type.  An unscoped
       enumeration shall not be later redeclared as scoped and each
       redeclaration shall include an enum-base specifying the same
       underlying type as in the original declaration." */
    if (earlier.is_scoped() != head.scoped) {
        if (earlier.is_scoped())
            return context.ill_formed(head.name, "dcl.enum",
                                      "enumeration previously declared as "
                                      "scoped");
        return context.ill_formed(head.name, "dcl.enum",
                                  "enumeration previously declared as "
                                  "unscoped");
    }
    bool earlier_fixed = earlier.has_fixed_underlying_type();
    if (earlier_fixed != (fixed != FundamentalType::None)) {
        if (earlier_fixed)
            return context.ill_formed(head.name, "dcl.enum",
                                      "enumeration previously declared with "
                                      "fixed underlying type");
        return context.ill_formed(head.name, "dcl.enum",
                                  "enumeration previously declared with "
                                  "nonfixed underlying type");
    }
    /* (types that depend: compared in each instantiation) */
    if (!dependent && !earlier.dependent_base() && earlier_fixed &&
        earlier.underlying_type() != fixed)
        return context.ill_formed(head.name, "dcl.enum", different_underlying,
                                  Type::fundamental(fixed),
                                  Type::fundamental(earlier.underlying_type()));
    if (!earlier_fixed)
        return done;
    Type base = Type::fundamental(fixed);
    if (dependent)
        base = *dependent;
    context.redeclared_with_base(earlier, {.type = base,
                                           .where = context.location(head.name),
                                           .defines = defining});
    return done;
}

/* [dcl.enum]/3, /4: the enumeration an enum-head declares, new or one
   declared before; `defining` for an enum-specifier */
Analysed<Enumeration>
EnumerationRules::enumeration_head(const syntax::EnumHeadParts &head,
                                   bool defining)
{
    /* [dcl.enum]/2: "The optional attribute-specifier-seq in the
       enum-head and the opaque-enum-declaration appertains to the
       enumeration" */
    AttributeEffects effects;
    if (Checked checked = attributes(context, head.attributes,
                                     AttributeSubject::Enumeration, effects);
        !checked)
        return checked.failure();
    SymbolAttributes others = effects.symbol.without_visibility();
    others.packed = false;
    others.guid = none_value;
    others.take_back(SymbolRequest::Imported);
    if (!others.asks_nothing())
        if (Checked checked = no_effects(context, effects); !checked)
            return checked.failure();
    SymbolAttributes given;
    given.packed = effects.symbol.packed;
    given.guid = effects.symbol.guid;
    given.advice = effects.symbol.advice;
    if (head.qualified)
        return context.not_yet(head.name, "dcl.enum",
                               "an enum-head-name with a "
                               "nested-name-specifier");
    Optional<Type> dependent;
    auto fixed = enum_base(head.base, head.scoped, dependent);
    if (!fixed)
        return fixed.failure();
    SyntaxElement at = head.name;
    if (!at)
        at = head.key;
    Location where = context.location(at);
    FundamentalType promotion = *fixed;
    if (*fixed != FundamentalType::None)
        promotion = ConversionRules(context).promoted(*fixed);
    /* an unnamed enumeration has no name to redeclare */
    if (!head.name) {
        Enumeration made = context.declare_enumeration(
            where, Name(0), head.scoped, *fixed, promotion);
        made.add_symbol_attributes(context, given);
        made.add_pragma_visibility(context, where);
        return made;
    }
    Name name = context.name(head.name);
    redeclared_parameter(context, context.location(head.name), name);
    if (Checked own = type_after_using(context, head.name, name); !own)
        return own.failure();
    auto previous = context.scope().find(name);
    /* [basic.scope.hiding]/2: another name of the scope hides the
       enumeration's */
    if (previous && NameLookup::hides(*previous)) {
        previous = none_value;
        if (auto type = context.scope().class_or_enumeration(name))
            previous = LookupEntry(*type).target();
    }
    if (!previous) {
        Enumeration made = context.declare_enumeration(where, name, head.scoped,
                                                       *fixed, promotion);
        if (dependent)
            context.depend_on_base(
                made, *dependent,
                context.location(EnumBase(head.base).type_specifier_seq()));
        made.add_symbol_attributes(context, given);
        made.add_pragma_visibility(context, where);
        return made;
    }
    auto earlier = previous->as_enumeration();
    /* [dcl.typedef]/7: "a class or enumeration shall not be declared with
       the same name as a typedef-name that is declared in that scope and
       refers to a type other than the class or enumeration itself" */
    if (auto aliased = previous->as_type_alias()) {
        auto aliased_enumeration = aliased->as_enumeration();
        if (!aliased_enumeration ||
            aliased_enumeration->name() != context.name(head.name)) {
            Failed failed = context.ill_formed(
                head.name, "dcl.typedef",
                "definition of type '{}' conflicts with typedef of the same "
                "name",
                context.name(head.name));
            context.note(previous->where(), "'{}' declared here",
                         context.name(head.name));
            return failed;
        }
        earlier = aliased_enumeration;
    }
    /* [dcl.type.elab]/3: the name of a class declared again as an
       enumeration (clang's words) */
    if (!earlier && previous->as_class())
        return context.ill_formed(head.key, "dcl.type.elab",
                                  "use of '{}' with tag type that does not "
                                  "match previous declaration",
                                  name);
    if (!earlier)
        return context.ill_formed(head.name, "basic.scope.declarative",
                                  "redefinition of '{}' as different kind "
                                  "of symbol",
                                  name);
    if (Checked same = redeclares(head, *fixed, dependent, *earlier, defining);
        !same)
        return same.failure();
    /* [basic.def.odr]/1: "No translation unit shall contain more than one
       definition of any ... enumeration type"; [class.mem]/5: a member
       declared twice */
    if (defining && earlier->is_defined())
        return context.ill_formed(head.name, "basic.def.odr",
                                  "redefinition of '{}'", name);
    context.declared_again(*earlier, context.location(head.name));
    if (Checked same = AccessRules(context).redeclared(head.name, *earlier);
        !same)
        return same.failure();
    /* [class.mem]/5: "A member shall not be declared twice in the
       member-specification" (clang: -Wredeclared-class-member, a warning
       of an opaque-enum-declaration) */
    if (!defining && context.scope().kind() == ScopeKind::Class)
        context.extension_warning(context.location(head.name),
                                  "redeclared-class-member",
                                  "class member cannot be redeclared");
    if (Checked again = redeclared_in_module(context, head.name, *earlier);
        !again)
        return again.failure();
    if (Checked same = same_guid(context, *earlier, effects.symbol,
                                 context.location(head.name));
        !same)
        return same.failure();
    earlier->add_symbol_attributes(context, {.guid = given.guid});
    return *earlier;
}

/* [dcl.enum]/3: "An opaque-enum-declaration is either a redeclaration of
   an enumeration in the current scope or a declaration of a new
   enumeration.  [Note: An enumeration declared by an
   opaque-enum-declaration has a fixed underlying type and is a complete
   type.]" */
Checked EnumerationRules::opaque_enum_declaration(OpaqueEnumDeclaration written)
{
    syntax::EnumHeadParts head = syntax::enum_head_parts(written);
    /* [dcl.enum]/2: "An opaque-enum-declaration declaring an unscoped
       enumeration shall not omit the enum-base." (GCC and clang take one
       that redeclares a defined enumeration, [impl.clang]) */
    if (!head.scoped && !head.base) {
        Optional<Declaration> previous;
        if (head.name && !head.qualified && !head.attributes)
            previous = context.scope().find(context.name(head.name));
        Optional<Enumeration> earlier;
        if (previous)
            earlier = previous->as_enumeration();
        if (earlier && earlier->is_scoped()) {
            Failed failed =
                context.ill_formed(head.name, "dcl.enum",
                                   "enumeration previously declared as scoped");
            context.note(earlier->where(), "previous declaration is here");
            return failed;
        }
        if (earlier && earlier->has_fixed_underlying_type()) {
            Failed failed =
                context.ill_formed(head.name, "dcl.enum",
                                   "enumeration previously declared with "
                                   "fixed underlying type");
            context.note(earlier->where(), "previous declaration is here");
            return failed;
        }
        if (!earlier || earlier->underlying_type() == FundamentalType::None)
            return context.not_yet(written, "dcl.enum",
                                   "an opaque-enum-declaration of an "
                                   "unscoped enumeration without an "
                                   "enum-base");
        /* [class.mem]/5 (clang: -Wredeclared-class-member) */
        if (context.scope().kind() == ScopeKind::Class)
            context.extension_warning(context.location(head.name),
                                      "redeclared-class-member",
                                      "class member cannot be redeclared");
        return done;
    }
    auto declared = enumeration_head(head, false);
    if (!declared)
        return declared.failure();
    return done;
}

/*
 *     elaborated-enum-specifier:
 *         enum nested-name-specifier_opt identifier
 *
 * [dcl.type.elab]: the enumeration the identifier names, found by
 * [basic.lookup.elab]; it names an enumeration declared before (one that
 * names none is ill-formed in C++, a forward reference clang takes as an
 * extension: refused)
 */
Analysed<Type>
EnumerationRules::elaborated_enumeration(ElaboratedEnumSpecifier written)
{
    elaborated_enum_key(syntax::enum_class_key(written));
    /* [temp.res]/5: enum T::E, the enumeration the instantiation finds */
    syntax::ElaboratedEnumParts parts = syntax::elaborated_enum_parts(written);
    if (parts.nested && parts.identifier) {
        auto qualified = qualifier(context, parts.nested);
        if (!qualified)
            return qualified.failure();
        if (qualified->dependent)
            return context.dependent_name_type(*qualified->dependent,
                                               context.name(parts.identifier),
                                               {}, ElaboratedKeyword::Enum);
    }
    auto named = enumeration_named(written, false);
    if (!named)
        return named.failure();
    return Type::of_enumeration(*named);
}

/* [dcl.type.elab]/3 ([impl.clang]): `key`, class or struct after enum
   (none: right), is an error that leaves the enumeration named */
void EnumerationRules::elaborated_enum_key(SyntaxElement key)
{
    if (!key)
        return;
    Location at = context.location(key);
    const char *spelled = "class";
    if (key.is(StandardKeyword::Struct))
        spelled = "struct";
    static constexpr const char *message =
        "reference to enumeration must use 'enum' not 'enum {}'";
    if (context.errors_trapped() ||
        context.is_error(DiagnosticId::ExtElaboratedEnumClass, at))
        context.ill_formed(key, "dcl.type.elab", message, spelled);
    else if (context.is_warning(DiagnosticId::ExtElaboratedEnumClass, at))
        context.warning(at, "elaborated-enum-class", message, spelled);
}

/* [class.friend]/3 ([impl.clang]): an enumeration declared a friend is
   ignored */
Analysed<Type>
EnumerationRules::friend_enumeration(ElaboratedEnumSpecifier written)
{
    SyntaxElement key = syntax::enum_class_key(written);
    elaborated_enum_key(key);
    const char *spelled = "enum";
    if (key && key.is(StandardKeyword::Struct))
        spelled = "enum struct";
    else if (key)
        spelled = "enum class";
    context.extension_warning(context.location(written), "friend-enum",
                              "elaborated enum specifier cannot be declared "
                              "as a friend");
    context.note(context.location(written), "remove '{}' to befriend an enum",
                 spelled);
    if (!key)
        if (auto named = enumeration_named(written, false); !named)
            return named.failure();
    return Type::fundamental(FundamentalType::Void);
}

/* [basic.lookup.elab]: the enumeration an elaborated-enum-specifier names,
   by unqualified or qualified lookup; `using_enum`: a
   using-enum-declaration's, which may name it through a typedef-name
   ([enum.udecl]/1, clang's words of each) */
Analysed<Enumeration>
EnumerationRules::enumeration_named(ElaboratedEnumSpecifier written,
                                    bool using_enum)
{
    syntax::ElaboratedEnumParts parts = syntax::elaborated_enum_parts(written);
    SyntaxElement id = parts.identifier;
    if (!id)
        return enumeration_of_template_id(written);
    Name name = context.name(id);
    Optional<Declaration> found;
    if (parts.nested) {
        /* [enum.udecl]/1: "shall not name a dependent type" */
        if (using_enum) {
            auto named = qualifier(context, parts.nested);
            if (!named)
                return named.failure();
            if (named->dependent)
                return context.ill_formed(id, "enum.udecl",
                                          "using-enum cannot name a dependent "
                                          "type");
        }
        auto region = nested_name_specifier(context, parts.nested);
        if (!region)
            return region.failure();
        auto looked_up = QualifiedNameRules(context).lookup(*region, name, id,
                                                            LookupFor::Type);
        if (!looked_up)
            return looked_up.failure();
        if (Checked checked =
                AccessRules(context).accessible_found(id, *looked_up);
            !checked)
            return checked.failure();
        found = looked_up->first();
        if (!found && using_enum)
            return context.ill_formed(id, "basic.lookup.qual",
                                      "unknown type name {}", name);
        if (!found)
            return not_found_in(context, id, *region, "enum");
    } else {
        auto looked_up =
            NameLookup(context, LookupFor::Type).unqualified(name, id);
        if (!looked_up)
            return looked_up.failure();
        found = looked_up->first();
        if (!found && using_enum)
            return context.ill_formed(id, "basic.lookup.unqual",
                                      "unknown type name {}", name);
        /* [basic.lookup.elab]/2: an enum that names nothing declared
           ([impl.clang]: its words) */
        if (!found)
            return context.ill_formed(id, "dcl.type.elab",
                                      "ISO C++ forbids forward references "
                                      "to 'enum' types");
    }
    if (auto enumeration = found->as_enumeration())
        return *enumeration;
    auto aliased = found->as_type_alias();
    if (using_enum && aliased) {
        if (auto enumeration = aliased->as_enumeration())
            return *enumeration;
        return context.ill_formed(id, "enum.udecl",
                                  "'{}' (aka '{}') is not an enumerated type",
                                  name, *aliased);
    }
    if (using_enum)
        return context.ill_formed(id, "enum.udecl",
                                  "'{}' is not an enumerated type", name);
    /* [dcl.type.elab]/2: "If the identifier or simple-template-id resolves
       to a typedef-name ([dcl.typedef], [temp.names]), the
       elaborated-type-specifier is ill-formed." */
    if (aliased)
        return context.ill_formed(id, "dcl.type.elab",
                                  "typedef '{}' cannot be referenced with the "
                                  "'enum' specifier",
                                  name);
    return context.ill_formed(written, "dcl.type.elab",
                              "use of '{}' with tag type that does not match "
                              "previous declaration",
                              name);
}

/* [enum.udecl]/1, as CWG2621 amends it: the enumeration a simple-template-id
   of an alias template names */
Analysed<Enumeration>
EnumerationRules::enumeration_of_template_id(ElaboratedEnumSpecifier written)
{
    syntax::ElaboratedEnumParts parts = syntax::elaborated_enum_parts(written);
    Optional<SimpleTemplateId> id = syntax::enum_template_id(written);
    if (!id)
        return context.not_yet(written, "dcl.type.elab",
                               "this elaborated-enum-specifier");
    Name name = context.name(id->template_name());
    Optional<Declaration> found;
    if (parts.nested) {
        auto region = nested_name_specifier(context, parts.nested);
        if (!region)
            return region.failure();
        auto looked_up = QualifiedNameRules(context).lookup(*region, name, *id,
                                                            LookupFor::Type);
        if (!looked_up)
            return looked_up.failure();
        if (Checked checked =
                AccessRules(context).accessible_found(*id, *looked_up);
            !checked)
            return checked.failure();
        found = looked_up->first();
    } else {
        auto looked_up =
            NameLookup(context, LookupFor::Type).unqualified(name, *id);
        if (!looked_up)
            return looked_up.failure();
        found = looked_up->first();
    }
    /* (a function or variable template, which a type's lookup passes over) */
    if (!found && !parts.nested) {
        auto other = NameLookup(context).unqualified(name, *id);
        if (!other)
            return other.failure();
        found = other->first();
    }
    if (!found || !found->as_template())
        return context.ill_formed(*id, "temp.names", "no template named '{}'",
                                  name);
    DeclarationKind templated = found->as_template()->templated();
    if (templated == DeclarationKind::Variable ||
        templated == DeclarationKind::Function)
        return context.ill_formed(*id, "enum.udecl",
                                  "{} is not an enumerated type", name);
    auto type = TemplateArgumentRules(rules).template_id_type(
        *id, *found->as_template());
    if (!type)
        return type.failure();
    /* [enum.udecl]/1: "shall not name a dependent type" */
    if (type->is_dependent())
        return context.ill_formed(*id, "enum.udecl",
                                  "using-enum cannot name a dependent type");
    if (auto enumeration = type->as_enumeration())
        return *enumeration;
    return context.ill_formed(*id, "enum.udecl",
                              "'{}' is not an enumerated type", *type);
}

/*
 *     using-enum-declaration:
 *         using elaborated-enum-specifier ;
 *
 * [enum.udecl]/1: "The elaborated-enum-specifier shall not name a dependent
 * type and the type shall have a reachable enum-specifier."
 * [enum.udecl]/2: "A using-enum-declaration introduces the enumerator names
 * of the named enumeration as if by a using-declaration for each
 * enumerator."
 */
Checked
EnumerationRules::using_enum_declaration(UsingEnumDeclaration written,
                                         Optional<MemberAccessGiven> member)
{
    ElaboratedEnumSpecifier specifier = written.elaborated_enum_specifier();
    auto named = enumeration_named(specifier, true);
    if (!named)
        return named.failure();
    SyntaxElement id = syntax::elaborated_enum_parts(specifier).identifier;
    if (!id)
        id = SyntaxElement(specifier);
    /* [enum.udecl]/1: "The elaborated-enum-specifier shall not name a
       dependent type": a template's own enumeration is one,
       [temp.dep.type]/9 */
    if (Declaration(*named).scope().is_templated())
        return context.ill_formed(id, "enum.udecl",
                                  "using-enum cannot name a dependent type");
    if (Checked made = TemplateRules(context).define(*named); !made)
        return made;
    if (!named->is_defined()) {
        Failed failed = context.ill_formed(
            id, "enum.udecl", "enumeration '{}' is incomplete", named->name());
        context.note(named->where(), "declared here");
        return failed;
    }
    if (member) {
        Declaration of = *context.scope().owner();
        if (!UsingRules(context).record_member_enumerator_using(
                {.of = of.index(),
                 .qualifier = named->index(),
                 .enumerator = none_value,
                 .at = context.location(id),
                 .access = member->access,
                 .access_written = member->written}))
            return context.ill_formed(id, "namespace.udecl",
                                      "redeclaration of using-enum "
                                      "declaration");
    }
    Checked used = UsingRules(context).enumerators_used(
        *named, context.location(id), member);
    /* (one in error is no part of the template's specializations) */
    if (!used && member)
        context.member_enumerator_usings.resize(
            context.member_enumerator_usings.size() - 1);
    return used;
}

/* [class.mem]/5: "A member shall not be declared twice in the
   member-specification": kept, unless the class has one of the same
   qualifier and name */
bool UsingRules::record_member_enumerator_using(
    const Context::MemberEnumeratorUsing &written)
{
    auto name_of = [](Declaration d) { return d.name(); };
    for (const Context::MemberEnumeratorUsing &earlier :
         context.member_enumerator_usings) {
        if (!(earlier.of == written.of) ||
            earlier.enumerator.has_value() != written.enumerator.has_value() ||
            !(earlier.qualifier == written.qualifier))
            continue;
        if (!written.enumerator ||
            name_of(context.declaration(*earlier.enumerator)) ==
                name_of(context.declaration(*written.enumerator)))
            return false;
    }
    context.member_enumerator_usings.append(written);
    return true;
}

/* [enum.udecl]/2: "as if by a using-declaration for each enumerator", at
   `at` */
Checked UsingRules::enumerators_used(Enumeration named, Location at,
                                     Optional<MemberAccessGiven> member)
{
    for (Enumerator e : named.enumerators())
        if (Checked used = enumerator_used(e, at, member); !used)
            return used;
    return done;
}

/* [namespace.udecl]/1: `e` introduced into the current scope */
Checked UsingRules::enumerator_used(Enumerator e, Location at,
                                    Optional<MemberAccessGiven> member)
{
    /* [namespace.udecl]/12: a using-declarator's target conflicts with
       another declaration of its name in the scope (clang's words; the
       same enumerator again is a redeclaration) */
    auto earlier = context.scope().find(e.name());
    if (earlier && !NameLookup::hides(e, *earlier)) {
        /* (of a class, another declaration all the same: the access of
           the last is the member's, [impl.clang]) */
        if (*earlier == e && !member)
            return done;
        if (!(*earlier == e)) {
            Failed failed = context.ill_formed(
                at, "namespace.udecl",
                "target of using declaration conflicts with declaration "
                "already in scope");
            context.note(e.where(), "target of using declaration");
            context.note(earlier->where(), "conflicting declaration");
            return failed;
        }
    }
    /* (a using-declaration is no entity of the class's member list: its
       access is given here, [namespace.udecl]/19) */
    Declaration made = context.declare_using(at, e);
    if (member)
        context.member_accessed(made, member->access, member->written);
    return done;
}

} // namespace cplusplus::sema

} // extern "C++"
