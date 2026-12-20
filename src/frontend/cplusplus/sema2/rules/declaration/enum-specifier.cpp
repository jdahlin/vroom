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
#include "declarations.h"
#include "../expression/expressions.h"
#include "../conversion/standard-conversions.h"
#include "../initialization/initialization.h"

namespace cplusplus::sema2
{

/* the value as a signed number, of a type of that signedness */
static bool is_negative(Context &context, EnumeratorValue v)
{
    return context.is_signed(v.type) && static_cast<int64_t>(v.value) < 0;
}

/* `v` is a value of `type` ([basic.fundamental]/4: one of its range) */
static bool representable(Context &context, EnumeratorValue v,
                          FundamentalType type)
{
    unsigned width = context.width(type);
    bool negative = is_negative(context, v);
    if (type == FundamentalType::Bool)
        return v.value <= 1;
    if (!context.is_signed(type)) {
        if (negative)
            return false;
        return width >= 64 || v.value < (uint64_t{1} << width);
    }
    if (width >= 64)
        return negative || v.value <= uint64_t{INT64_MAX};
    int64_t s = static_cast<int64_t>(v.value);
    int64_t limit = int64_t{1} << (width - 1);
    if (negative)
        return s >= -limit;
    return v.value < static_cast<uint64_t>(limit);
}

/* [dcl.enum]/5: "Otherwise the type of the enumerator is the same as that
   of the preceding enumerator unless the incremented value is not
   representable in that type, in which case the type is an unspecified
   integral type sufficient to contain the incremented value": of the
   standard ones, the first of at least its
   width that holds it ([impl.clang]) */
static Optional<FundamentalType> wider_type(Context &context, EnumeratorValue v)
{
    static constexpr std::array order = {
        FundamentalType::Int,         FundamentalType::UnsignedInt,
        FundamentalType::LongInt,     FundamentalType::UnsignedLongInt,
        FundamentalType::LongLongInt, FundamentalType::UnsignedLongLongInt,
    };
    unsigned width = context.width(v.type);
    for (FundamentalType candidate : order)
        if (context.width(candidate) >= width &&
            representable(context, v, candidate))
            return candidate;
    return none_value;
}

Analysed<Type> DeclarationRules::enum_specifier(EnumSpecifier written)
{
    syntax::EnumHeadParts head = syntax::enum_head_parts(written);
    auto declared = enumeration_head(head, true);
    if (!declared)
        return declared.failure();
    Enumeration e = *declared;
    /* [dcl.enum]/5: before the closing brace an enumerator has the type of
       its value, or of a fixed underlying type that type */
    FundamentalType fixed = e.underlying_type();
    if (!e.has_fixed_underlying_type())
        fixed = FundamentalType::None;
    ScratchFrame<SyntaxElement> definitions(context.scratch);
    syntax::enumerator_definitions(written, &definitions);
    /* [dcl.enum]/11: "Each scoped enumerator is declared in the scope of
       the enumeration", entered for its enumerator-list; an unscoped one
       in the scope containing the enum-specifier */
    Checked listed = done;
    if (e.is_scoped()) {
        EnteredScope region(context, e.members());
        listed = enumerator_list(definitions, e, fixed);
    } else {
        listed = enumerator_list(definitions, e, fixed);
    }
    if (!listed)
        return listed.failure();
    if (Checked completed = complete_enumeration(written, e, fixed); !completed)
        return completed.failure();
    return Type::of_enumeration(e);
}

/* [dcl.enum]/2: the enumerators in order, each after the one before */
Checked
DeclarationRules::enumerator_list(const ScratchFrame<SyntaxElement> &written,
                                  Enumeration e, FundamentalType fixed)
{
    Optional<EnumeratorValue> previous;
    for (SyntaxElement d : written) {
        auto value = enumerator_definition(d, e, fixed, previous);
        if (!value)
            return value.failure();
        previous = *value;
    }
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
Analysed<EnumeratorValue>
DeclarationRules::enumerator_definition(SyntaxElement written, Enumeration e,
                                        FundamentalType fixed,
                                        Optional<EnumeratorValue> previous)
{
    SyntaxElement id = written;
    SyntaxElement initializer;
    if (!written.is_token()) {
        auto valued = EnumeratorWithValue(written).valued();
        id = valued.enumerator();
        initializer = valued.value();
        if (!id.is_token())
            return context.not_yet(written, "dcl.attr.grammar",
                                   "an attribute of an enumerator");
    }
    EnumeratorValue value;
    if (fixed != FundamentalType::None)
        value.type = fixed;
    if (initializer) {
        auto found = enumerator_value(initializer, fixed);
        if (!found)
            return found.failure();
        value = *found;
    } else if (previous) {
        /* [dcl.enum]/2: "An enumerator-definition without an initializer
           gives the enumerator the value obtained by increasing the value
           of the previous enumerator by one" */
        value = *previous;
        value.value++;
        if (context.is_signed(value.type) && context.width(value.type) < 64) {
            /* (sign-extended: the increment of -1 is 0) */
            unsigned width = context.width(value.type);
            uint64_t mask = (uint64_t{1} << width) - 1;
            uint64_t sign = uint64_t{1} << (width - 1);
            value.value = ((value.value & mask) ^ sign) - sign;
            if (!is_negative(context, *previous) && is_negative(context, value))
                value.value = previous->value + 1;
        }
        bool wrapped = previous->value == UINT64_MAX && value.value == 0 &&
                       !context.is_signed(previous->type);
        if (fixed != FundamentalType::None &&
            (wrapped || !representable(context, value, fixed)))
            return context.ill_formed(id, "dcl.enum",
                                      "enumerator value is not representable "
                                      "in the underlying type '{}'",
                                      Type::fundamental(fixed));
        if (wrapped)
            return context.not_yet(id, "dcl.enum",
                                   "an enumerator value of more than 64 bits");
        if (fixed == FundamentalType::None &&
            !representable(context, value, previous->type)) {
            auto wider = wider_type(context, value);
            if (!wider)
                return context.not_yet(id, "dcl.enum",
                                       "an enumerator value of more than "
                                       "64 bits");
            value.type = *wider;
        }
    }
    Name name = context.name(id);
    /* [basic.scope.declarative]/4: no other declaration of the name in
       the scope it is declared in (clang: "redefinition of enumerator"
       of another enumerator) */
    if (auto earlier = context.scope().find(name)) {
        if (earlier->as_enumerator())
            return context.ill_formed(id, "basic.scope.declarative",
                                      "redefinition of enumerator '{}'", name);
        return context.ill_formed(id, "basic.scope.declarative",
                                  "redefinition of '{}' as different kind "
                                  "of symbol",
                                  name);
    }
    context.declare_enumerator(context.location(id), name, e, value.type,
                               value.value);
    return value;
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
DeclarationRules::enumerator_value(SyntaxElement initializer,
                                   FundamentalType fixed)
{
    auto analysed = ExpressionRules(context).expression(initializer);
    if (!analysed)
        return analysed.failure();
    Expression prvalue = *analysed;
    if (!prvalue.is_prvalue())
        prvalue = context.lvalue_to_rvalue(prvalue);
    Type type = prvalue.type().unqualified();
    /* [expr.const]/10: an integral constant expression is "of integral or
       unscoped enumeration type" (a converted constant expression of an
       integral type allows no other source but those either,
       [expr.const]/10's conversions) */
    if (!type.is_integral() && !type.is_unscoped_enumeration()) {
        if (type.is_floating_point() || type.is_enumeration())
            return context.ill_formed(initializer, "dcl.enum",
                                      "expression is not an integral "
                                      "constant expression");
        return context.not_yet(initializer, "dcl.enum",
                               "an enumerator initializer of this type");
    }
    InitializationRules initialization(context);
    auto constant = initialization.constant_value(prvalue);
    if (!constant)
        return constant.failure();
    if (!*constant) {
        Failed failed = context.ill_formed(initializer, "expr.const",
                                           "expression is not an integral "
                                           "constant expression");
        initialization.explain_not_constant(prvalue, type);
        return failed;
    }
    EnumeratorValue value{.value = **constant, .type = type.fundamental_type()};
    if (type.fundamental_type() == FundamentalType::Int128 ||
        type.fundamental_type() == FundamentalType::UnsignedInt128 ||
        type.fundamental_type() == FundamentalType::BitPreciseInt ||
        type.fundamental_type() == FundamentalType::UnsignedBitPreciseInt)
        return context.not_yet(initializer, "dcl.enum",
                               "an enumerator of a type of more than 64 "
                               "bits");
    if (fixed == FundamentalType::None)
        return value;
    /* [expr.const]/10: "integral conversions other than narrowing
       conversions" ([dcl.init.list]/7.4: a value that does not fit) */
    if (!representable(context, value, fixed))
        return context.ill_formed(
            initializer, "dcl.init.list",
            "enumerator value evaluates to {}, which cannot be narrowed to "
            "type '{}'",
            ModelInteger{.value = value.value,
                         .is_signed = context.is_signed(value.type)},
            Type::fundamental(fixed));
    OperationValue converted =
        context.converted_value(value.value, value.type, fixed);
    return EnumeratorValue{.value = converted.value, .type = fixed};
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
Checked DeclarationRules::complete_enumeration(SyntaxRef written, Enumeration e,
                                               FundamentalType fixed)
{
    if (fixed != FundamentalType::None) {
        context.define_enumeration(e, fixed, e.promotion_type());
        return done;
    }
    /* the bits the values need: of a non-negative value its active bits,
       of a negative one its bits as a signed number */
    unsigned positive_bits = 0, negative_bits = 0;
    for (Enumerator enumerator : e.enumerators()) {
        EnumeratorValue v{.value = enumerator.value(),
                          .type = enumerator.type().fundamental_type()};
        if (is_negative(context, v)) {
            auto s = static_cast<int64_t>(v.value);
            unsigned bits = 65 - static_cast<unsigned>(
                                     std::countl_one(static_cast<uint64_t>(s)));
            negative_bits = std::max(negative_bits, bits);
        } else {
            unsigned bits =
                64 - static_cast<unsigned>(std::countl_zero(v.value));
            positive_bits = std::max(positive_bits, bits);
        }
    }
    unsigned int_width = context.width(FundamentalType::Int);
    unsigned long_width = context.width(FundamentalType::LongInt);
    unsigned long_long_width = context.width(FundamentalType::LongLongInt);
    FundamentalType underlying = FundamentalType::Int;
    FundamentalType promotion = FundamentalType::Int;
    if (negative_bits) {
        if (negative_bits <= int_width && positive_bits < int_width)
            underlying = FundamentalType::Int;
        else if (negative_bits <= long_width && positive_bits < long_width)
            underlying = FundamentalType::LongInt;
        else if (negative_bits <= long_long_width &&
                 positive_bits < long_long_width)
            underlying = FundamentalType::LongLongInt;
        else
            return context.ill_formed(written, "dcl.enum",
                                      "enumeration values exceed range of "
                                      "largest integer");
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
    context.define_enumeration(e, underlying, promotion, value_bits,
                               negative_bits != 0);
    return done;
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
Analysed<FundamentalType> DeclarationRules::enum_base(SyntaxElement base,
                                                      bool scoped)
{
    if (!base) {
        if (scoped)
            return FundamentalType::Int;
        return FundamentalType::None;
    }
    auto type = decl_specifier_seq(EnumBase(base).type_specifier_seq(), false);
    if (!type)
        return type.failure();
    Type named = type->unqualified();
    if (!named.is_integral())
        return context.ill_formed(base, "dcl.enum",
                                  "non-integral type '{}' is an invalid "
                                  "underlying type",
                                  named);
    switch (named.fundamental_type()) {
    case FundamentalType::Int128:
    case FundamentalType::UnsignedInt128:
    case FundamentalType::BitPreciseInt:
    case FundamentalType::UnsignedBitPreciseInt:
        return context.not_yet(base, "dcl.enum",
                               "an underlying type of more than 64 bits");
    default:
        return named.fundamental_type();
    }
}

/* [dcl.enum]/3, /4: the enumeration an enum-head declares, new or one
   declared before; `defining` for an enum-specifier */
Analysed<Enumeration>
DeclarationRules::enumeration_head(const syntax::EnumHeadParts &head,
                                   bool defining)
{
    if (head.attributes)
        return context.not_yet(head.attributes, "dcl.attr.grammar",
                               "an attribute");
    if (head.qualified)
        return context.not_yet(head.name, "dcl.enum",
                               "an enum-head-name with a "
                               "nested-name-specifier");
    auto fixed = enum_base(head.base, head.scoped);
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
    if (!head.name)
        return context.declare_enumeration(where, Name(0), head.scoped, *fixed,
                                           promotion);
    Name name = context.name(head.name);
    auto previous = context.scope().find(name);
    if (!previous)
        return context.declare_enumeration(where, name, head.scoped, *fixed,
                                           promotion);
    auto earlier = previous->as_enumeration();
    /* [dcl.typedef]/7: "a class or enumeration shall not be declared with
       the same name as a typedef-name that is declared in that scope and
       refers to a type other than the class or enumeration itself" */
    if (auto aliased = previous->as_type_alias()) {
        auto aliased_enumeration = aliased->as_enumeration();
        if (!aliased_enumeration)
            return context.ill_formed(head.name, "dcl.typedef",
                                      "typedef redefinition with different "
                                      "types");
        earlier = aliased_enumeration;
    }
    if (!earlier)
        return context.ill_formed(head.name, "basic.scope.declarative",
                                  "redefinition of '{}' as different kind "
                                  "of symbol",
                                  name);
    /* [dcl.enum]/3: "A scoped enumeration shall not be later redeclared
       as unscoped or with a different underlying type.  An unscoped
       enumeration shall not be later redeclared as scoped and each
       redeclaration shall include an enum-base specifying the same
       underlying type as in the original declaration." */
    if (earlier->is_scoped() != head.scoped) {
        if (earlier->is_scoped())
            return context.ill_formed(head.key, "dcl.enum",
                                      "enumeration previously declared as "
                                      "scoped");
        return context.ill_formed(head.key, "dcl.enum",
                                  "enumeration previously declared as "
                                  "unscoped");
    }
    bool earlier_fixed = earlier->has_fixed_underlying_type();
    if (earlier_fixed != (*fixed != FundamentalType::None)) {
        if (earlier_fixed)
            return context.ill_formed(head.name, "dcl.enum",
                                      "enumeration previously declared with "
                                      "fixed underlying type");
        return context.ill_formed(head.name, "dcl.enum",
                                  "enumeration previously declared with "
                                  "nonfixed underlying type");
    }
    if (earlier_fixed && earlier->underlying_type() != *fixed)
        return context.ill_formed(
            head.base, "dcl.enum",
            "enumeration redeclared with different underlying type '{}' (was "
            "'{}')",
            Type::fundamental(*fixed),
            Type::fundamental(earlier->underlying_type()));
    /* [basic.def.odr]/1: "No translation unit shall contain more than one
       definition of any ... enumeration type"; [class.mem]/5: a member
       declared twice */
    if (defining && earlier->is_defined())
        return context.ill_formed(head.name, "basic.def.odr",
                                  "redefinition of '{}'", name);
    if (!defining && context.scope().kind() == ScopeKind::Class)
        return context.ill_formed(head.name, "class.mem",
                                  "a member declared twice");
    return *earlier;
}

/* [dcl.enum]/3: "An opaque-enum-declaration is either a redeclaration of
   an enumeration in the current scope or a declaration of a new
   enumeration.  [Note: An enumeration declared by an
   opaque-enum-declaration has a fixed underlying type and is a complete
   type.]" */
Checked DeclarationRules::opaque_enum_declaration(OpaqueEnumDeclaration written)
{
    syntax::EnumHeadParts head = syntax::enum_head_parts(written);
    /* [dcl.enum]/2: "An opaque-enum-declaration declaring an unscoped
       enumeration shall not omit the enum-base." (GCC and clang take one
       that redeclares a defined enumeration, [impl.clang]) */
    if (!head.scoped && !head.base)
        return context.not_yet(written, "dcl.enum",
                               "an opaque-enum-declaration of an unscoped "
                               "enumeration without an enum-base");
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
DeclarationRules::elaborated_enumeration(ElaboratedEnumSpecifier written)
{
    if (written.nested_name_specifier() || !written.identifier())
        return context.not_yet(written, "dcl.type.elab",
                               "this elaborated-enum-specifier");
    Name name = context.name(written.identifier());
    auto found = context.unqualified_lookup(name).first();
    if (!found)
        return context.not_yet(written, "dcl.type.elab",
                               "a forward reference to an enumeration");
    auto enumeration = found->as_enumeration();
    if (!enumeration)
        return context.ill_formed(written.identifier(), "dcl.type.elab",
                                  "use of '{}' with tag type that does not "
                                  "match previous declaration",
                                  name);
    if (enumeration->underlying_type() == FundamentalType::None)
        return context.not_yet(written, "dcl.enum",
                               "an enumeration named before its closing "
                               "brace");
    return Type::of_enumeration(*enumeration);
}

} // namespace cplusplus::sema2
