/*
 * type-traits.cpp: [ext:clang_type_traits] (clang Language Extensions,
 * Type Trait Primitives): the compiler's answers to <type_traits>'
 * questions, a constant of type bool (std::size_t for __array_rank).  The
 * old analysis's ext/clang/type-traits.cpp and class-traits.cpp, for the
 * types sema2's model has: the traits of a type's category, __is_same,
 * and the properties of [class.prop] and [basic.types] of a scalar, an
 * array and a class.  A class of the model has only implicitly-declared
 * special members, no virtual function, base class, or cv-qualified or
 * reference member: it is trivially copyable, trivial unless a default
 * member initializer makes its default constructor non-trivial, and its
 * other properties are its members' and their accesses.
 *
 *     clang-type-trait-expression:
 *         clang-type-trait ( clang-type-trait-argument-list )
 */
#include "expressions.h"
#include "class-traits.h"
#include "literal-type.h"
#include "../class/special-members.h"
#include "../template/templates.h"
#include "../../context/expression-nodes.h"
#include "../declaration/declarations.h"
#include "../initialization/initialization.h"
#include "../../context/restore.h"

namespace cplusplus::sema2
{

static Optional<TypeTraitKind> trait_named(Context &context,
                                           SyntaxElement keyword)
{
    for (const TraitRow &row : type_traits)
        if (context.spells(keyword, row.name))
            return row.kind;
    for (const TraitSpelling &alias : type_trait_aliases)
        if (context.spells(keyword, alias.name))
            return alias.trait;
    return none_value;
}

/* a type with its array extents taken off ([basic.types]/9: "Scalar
   types, trivial class types ([class.prop]), arrays of such types and
   cv-qualified versions of these types are collectively called trivial
   types", and so for the other properties) */
struct WithoutExtents {
    Type element;
    bool array = false, unbounded = false;
};
static bool of_no_elements(ArrayType array)
{
    return array.has_bound() && !array.bound();
}

static WithoutExtents without_extents(Type t)
{
    WithoutExtents w{.element = t};
    while (auto array = w.element.as_array()) {
        if (!w.array && !array->has_bound())
            w.unbounded = true;
        w.array = true;
        w.element = array->element();
    }
    return w;
}

/* [dcl.constexpr]/3, [class.dtor]/9: a constexpr destructor, or an implicit
   one whose subobjects' are */
static bool constexpr_destructor(Class c)
{
    if (!c.has_nontrivial_destructor())
        return true;
    if (auto declared = c.provided_destructor())
        return declared->constexpr_kind() != ConstexprKind::None;
    /* (a union's is deleted or trivial) */
    if (c.key() == ClassKey::Union)
        return true;
    if (c.has_virtual_bases())
        return false;
    bool all = true;
    for (BaseClass base : c.bases())
        all = all && constexpr_destructor(base.base);
    for (Declaration d : c.members())
        if (auto member = d.as_data_member())
            if (auto inner = without_extents(member->type()).element.as_class())
                all = all && constexpr_destructor(*inner);
    return all;
}

/* [basic.types]/10.5.2: a constexpr constructor or constructor template of
   `c`'s, declared or inherited, that is no copy or move constructor */
static bool has_constexpr_constructor(Class c)
{
    bool found = false;
    for (Declaration d : c.members()) {
        if (auto using_ = d.as_base_using();
            using_ && using_->constructors && using_->qualifier.as_class()) {
            found = found ||
                    has_constexpr_constructor(*using_->qualifier.as_class());
            continue;
        }
        Optional<Function> f = d.as_function();
        if (auto t = d.as_template(); t && t->pattern())
            f = t->pattern()->as_function();
        if (!f || !f->is_constructor())
            continue;
        /* (a defaulted default constructor's subobjects are literal) */
        bool constexpr_ = f->constexpr_kind() != ConstexprKind::None ||
                          (f->is_defaulted() && f->parameters().empty());
        if (!constexpr_)
            continue;
        if (f->parameters().size() != 1) {
            found = true;
            continue;
        }
        auto reference = (*f->parameters().begin()).type.as_reference();
        found =
            found || !reference || !reference->referred().as_class() ||
            Declaration(*reference->referred().as_class()) != Declaration(c);
    }
    return found;
}

/* [basic.types]/10.5.2: "is either a closure type, an aggregate type, or
   has at least one constexpr constructor or constructor template
   (possibly inherited from a base class) that is not a copy or move
   constructor" */
static bool constexpr_constructible(Class c)
{
    if (c.is_aggregate())
        return true;
    if (!c.has_constructors())
        return !c.has_virtual_bases();
    return has_constexpr_constructor(c);
}

/* [basic.types]/10.5.3: "if it is a union, at least one of its non-static
   data members is of non-volatile literal type"; /10.5.4: "if it is not a
   union, all of its non-static data members and base classes are of
   non-volatile literal types" */
static bool is_literal(Class c)
{
    if (!constexpr_destructor(c) || !constexpr_constructible(c))
        return false;
    bool union_ = c.key() == ClassKey::Union;
    uint32_t members = 0;
    uint32_t literal = 0;
    for (Declaration d : c.members())
        if (auto member = d.as_data_member()) {
            members++;
            if (!without_extents(member->type()).element.is_volatile() &&
                is_literal(member->type()))
                literal++;
        }
    if (union_)
        return !members || literal;
    for (BaseClass base : c.bases())
        if (base.virtual_ || !is_literal(base.base))
            return false;
    return members == literal;
}

/* [basic.types]/10: void, a scalar, a reference, an array of literal type,
   a literal class */
bool is_literal(Type type)
{
    Type element = without_extents(type).element;
    if (auto c = element.as_class())
        return is_literal(*c);
    return !element.as_function_type();
}

/* [temp.inst]/2: the class whose definition `trait` reads of `t` (by
   the trait's completeness policy: the type itself, an array's element,
   a bounded array's element, or none), which is completed first: a
   specialization the trait does not read stays unbegun, so an explicit
   specialization may still follow */
static Optional<Class> required_class(TypeTraitKind trait, Type t)
{
    WithoutExtents w = without_extents(t);
    auto c = w.element.unqualified().as_class();
    switch (trait_row(trait).completeness) {
    case Completeness::None:
        return none_value;
    case Completeness::Itself:
        if (w.array)
            return none_value;
        return c;
    case Completeness::BoundedElement:
        if (w.unbounded)
            return none_value;
        return c;
    case Completeness::Element:
        return c;
    }
    return none_value;
}

/* [class.mem]/7: a member class template's specialization named while the
   class around it is being defined, whose default member initializers are
   not yet usable */
static bool within_incomplete_class(Type t)
{
    if (t.as_array())
        return false;
    auto c = t.unqualified().as_class();
    if (!c || !c->specialization())
        return false;
    Class within = *c;
    while (auto outer = within.scope().owner()) {
        auto around = outer->as_class();
        if (!around)
            break;
        within = *around;
    }
    return within != *c && !within.is_pattern() && !within.is_defined();
}

/* the answer of a trait of one type */

static uint64_t answer(Context &context, TypeTraitKind trait, Type t)
{
    /* (an array's cv-qualifiers are its elements', [basic.type.qualifier]/3:
       it is its own unqualified type here) */
    Type u = t;
    if (!t.as_array())
        u = t.unqualified();
    WithoutExtents w = without_extents(t);
    Type e = w.element.unqualified();
    Optional<Class> c = e.as_class();
    if (w.array)
        c = none_value;
    bool is_void = u.is_void();
    bool reference = static_cast<bool>(u.as_reference());
    bool function = static_cast<bool>(u.as_function_type());
    bool is_union = false;
    if (auto k = u.as_class())
        is_union = k->key() == ClassKey::Union;
    /* [basic.fundamental]/15: void, std::nullptr_t and the arithmetic
       types */
    bool fundamental = u.form() == TypeForm::Fundamental || u.as_complex();
    /* (of a scalar and of a class of the model: trivial, [basic.types]/9;
       a function, a reference and void are not object types) */
    bool object = !function && !reference && !is_void;
    /* [impl.clang]: an _Atomic type is no class, scalar, fundamental or
       compound type, nor trivially copyable (a class with one as a member
       may be) */
    bool atomic = e.as_atomic().has_value();
    switch (trait) {
    case TypeTraitKind::IsVoid:
        return is_void;
    case TypeTraitKind::IsIntegral:
        return u.is_integral();
    /* [ext:gnu_complex]: a complex type is arithmetic, and floating-point
       as its parts are ([impl.clang]) */
    case TypeTraitKind::IsFloatingPoint:
        if (auto complex = u.as_complex())
            return complex->part().is_floating_point();
        return u.is_floating_point();
    case TypeTraitKind::IsArithmetic:
        return u.is_arithmetic() || u.as_complex();
    /* [ext:gnu_zero_length_array] [impl.clang]: T[0] is no array of
       [dcl.array]/1, whose bound is greater than zero */
    case TypeTraitKind::IsArray:
        return u.as_array() && !of_no_elements(*u.as_array());
    case TypeTraitKind::IsBoundedArray:
        return u.as_array() && u.as_array()->has_bound() &&
               !of_no_elements(*u.as_array());
    case TypeTraitKind::IsUnboundedArray:
        return u.as_array() && !u.as_array()->has_bound();
    case TypeTraitKind::IsPointer:
        return static_cast<bool>(u.as_pointer());
    case TypeTraitKind::IsLvalueReference:
        return reference && u.as_reference()->is_lvalue();
    case TypeTraitKind::IsRvalueReference:
        return reference && !u.as_reference()->is_lvalue();
    case TypeTraitKind::IsReference:
        return reference;
    case TypeTraitKind::IsFunction:
        return function;
    /* [dcl.enum]/2: an enumeration type, scoped or unscoped */
    case TypeTraitKind::IsEnum:
        return u.is_enumeration();
    case TypeTraitKind::IsScopedEnum:
        return u.is_scoped_enumeration();
    case TypeTraitKind::IsMemberPointer:
        return u.as_member_pointer().has_value();
    case TypeTraitKind::IsMemberFunctionPointer:
        return u.as_member_pointer() && u.as_member_pointer()->to_function();
    case TypeTraitKind::IsMemberObjectPointer:
        return u.as_member_pointer() && !u.as_member_pointer()->to_function();
    case TypeTraitKind::IsClass:
        return u.as_class() && !is_union;
    case TypeTraitKind::IsUnion:
        return is_union;
    case TypeTraitKind::IsFundamental:
        return fundamental;
    case TypeTraitKind::IsScalar:
        return u.is_scalar();
    /* [basic.compound]/1 */
    case TypeTraitKind::IsCompound:
        return !fundamental && !u.as_atomic();
    /* [basic.types]/8: "An object type is a (possibly cv-qualified) type
       that is not a function type, not a reference type, and not cv
       void." */
    case TypeTraitKind::IsObject:
        return object;
    /* [basic.type.qualifier]/3: an array's cv-qualifiers are its
       elements' */
    case TypeTraitKind::IsConst:
        return w.element.is_const();
    case TypeTraitKind::IsVolatile:
        return w.element.is_volatile();
    /* [meta.unary.prop] is_signed: "If is_arithmetic_v<T> is true, the
       same result as T(-1) < T(0); otherwise, false" */
    case TypeTraitKind::IsSigned:
        return u.is_floating_point() ||
               (u.is_integral() &&
                u.fundamental_type() != FundamentalType::Bool &&
                context.is_signed(u.fundamental_type()));
    case TypeTraitKind::IsUnsigned:
        return u.is_integral() &&
               (u.fundamental_type() == FundamentalType::Bool ||
                !context.is_signed(u.fundamental_type()));
    /* [meta.unary.prop.query] rank: the number of dimensions */
    case TypeTraitKind::ArrayRank: {
        uint64_t rank = 0;
        Type k = u;
        while (auto array = k.as_array()) {
            k = array->element();
            rank++;
        }
        return rank;
    }
    /* [class.prop]/1, /2: trivially copyable and trivial classes; a scalar
       is ([basic.types]/9) */
    /* [class.prop]/2: "A trivial class is a class that is trivially
       copyable and has one or more eligible default constructors, all of
       which are trivial" */
    case TypeTraitKind::IsTrivial:
        if (auto k = e.as_class())
            /* (clang: a constructor template callable without arguments, its
               constraints not asked, is a default constructor that is not
               trivial; not so of __is_pod) */
            return object && has_trivial_default(*k) &&
                   !k->has_default_constructor_template() &&
                   SpecialMemberRules(context).is_trivially_copyable(*k);
        return object && !atomic;
    case TypeTraitKind::IsTriviallyCopyable:
        if (auto k = e.as_class())
            return object && !atomic &&
                   SpecialMemberRules(context).is_trivially_copyable(*k);
        return object && !atomic;
    case TypeTraitKind::IsStandardLayout:
        if (auto k = e.as_class())
            return k->is_standard_layout();
        return object && !u.as_atomic();
    case TypeTraitKind::IsPod:
        return object && is_pod(context, e);
    case TypeTraitKind::IsLiteral:
        return is_literal(t);
    /* [dcl.init.aggr]/1: an array, or a class with "no user-declared or
       inherited constructors", "no private or protected direct non-static
       data members" and "no virtual, private, or protected direct base
       classes" (and no virtual function: not in the model) */
    case TypeTraitKind::IsAggregate:
        if (u.as_array() || u.as_vector())
            return true;
        if (auto k = u.as_class())
            return k->is_aggregate();
        return false;
    /* [meta.unary.prop] is_empty: "T is a class type, but not a union type,
       with no non-static data members other than subobjects of zero size"
       (no virtual function or virtual base class in the model) */
    case TypeTraitKind::IsEmpty:
        return c && !is_union && !u.as_array() && c->is_empty();
    /* [meta.unary.prop] is_polymorphic: "T is a polymorphic class
       ([class.virtual])" */
    case TypeTraitKind::IsPolymorphic:
        return c && c->is_polymorphic();
    /* is_final: "T is a class type marked with the class-virt-specifier
       final"; has_virtual_destructor: "T has a virtual destructor" */
    case TypeTraitKind::IsFinal:
        return c && c->is_final();
    case TypeTraitKind::HasVirtualDestructor:
        return c && c->virtual_destructor_slot();
    case TypeTraitKind::IsAbstract:
        return c && c->is_abstract();
    /* [meta.unary.prop] is_destructible: "Either T is a reference type, or
       T is a complete object type for which the expression
       declval<U&>().~U() is well-formed"; a class of the model's
       destructor does not throw; is_trivially_destructible: "the
       destructor is known to be trivial" ([class.dtor]/8, of an array's
       element) */
    case TypeTraitKind::IsTriviallyDestructible:
    case TypeTraitKind::IsDestructible:
    case TypeTraitKind::IsNothrowDestructible:
        if (auto element = e.as_class(); element && !w.unbounded) {
            Destruction ended = destruction(context, *element);
            if (!ended.accessible() ||
                (trait == TypeTraitKind::IsNothrowDestructible &&
                 !ended.nothrow) ||
                (trait == TypeTraitKind::IsTriviallyDestructible &&
                 element->has_nontrivial_destructor()))
                return false;
        }
        return !function && !is_void && !w.unbounded;
    /* [ext:clang_type_traits] __has_trivial_constructor: a scalar or an
       array of one, and a class whose default constructor is trivial */
    case TypeTraitKind::HasTrivialConstructor:
        if (auto element = e.as_class())
            return has_trivial_default(*element);
        return !function && !is_void && !reference;
    /* __has_trivial_destructor: also a reference, and a deleted one */
    case TypeTraitKind::HasTrivialDestructor:
        if (auto element = e.as_class())
            return !element->has_nontrivial_destructor();
        return !function && !is_void;
    /* (TraitRow::answer: another function's, or an expression's) */
    default:
        VBUG("a trait type-traits.cpp does not answer");
    }
}

Analysed<Expression>
ExpressionRules::type_trait(ClangTypeTraitExpression written)
{
    ScratchFrame<SyntaxElement> argument(context.scratch);
    SyntaxElement keyword = syntax::type_trait_keyword(written);
    uint32_t arguments = syntax::type_trait_arguments(written, argument);
    auto trait = trait_named(context, keyword);
    bool lvalue = context.spells(keyword, "__is_lvalue_expr");
    if (lvalue || context.spells(keyword, "__is_rvalue_expr"))
        return value_category_trait(written, keyword, lvalue, argument,
                                    arguments);
    if (trait == TypeTraitKind::ArrayExtent)
        return array_extent(written, keyword, argument, arguments);
    if (!trait)
        return context.not_yet(written, "ext:clang_type_traits",
                               "this type trait");
    const TraitRow &shape = trait_row(*trait);
    /* [temp.variadic]/5: an argument may be a pack expansion, its `...`
       the element after it */
    uint32_t expansions = 0;
    for (uint32_t i = 0; i < arguments; i++)
        expansions += static_cast<uint32_t>(
            argument[i].is(PreprocessingOpOrPunc::Ellipsis));
    /* [impl.clang] how many arguments each takes is not grammar, and is
       asked of them as written */
    uint32_t written_types = arguments - expansions;
    if (written_types < shape.arity ||
        (written_types != shape.arity && !shape.variadic))
        return wrong_arity(keyword, shape.arity, written_types);
    /* (not on the scratch stack: analysing the trait grows it) */
    OwnedArray<Type> types;
    DeclarationRules declarations(context);
    /* each type is analysed whatever another's was */
    Failures failures;
    for (uint32_t i = 0; i < arguments; i++) {
        if (argument[i].is(PreprocessingOpOrPunc::Ellipsis))
            continue;
        SyntaxElement id = syntax::trait_argument_type_id(argument[i]);
        if (!id) {
            failures.add(context.not_yet(argument[i], "ext:clang_type_traits",
                                         "a type trait of an expression"));
            continue;
        }
        auto type = declarations.type_id(id);
        failures.add(type);
        if (!type)
            continue;
        if (auto array = type->as_array(); array && array->is_variable()) {
            failures.add(
                context.not_yet(id, "ext:clang_vla",
                                "a type trait of a variable length array"));
            continue;
        }
        bool expanded = i + 1 < arguments &&
                        argument[i + 1].is(PreprocessingOpOrPunc::Ellipsis);
        if (expanded)
            types.append(context.pack_expansion(*type));
        else
            types.append(*type);
    }
    if (failures)
        return failures.failed();
    return trait_value(context.location(keyword), *trait,
                       {types.data(), types.size()});
}

/* [ext:clang_type_traits] `which` asked about `types`; of a dependent
   type, a value-dependent expression, asked again at each instantiation
   ([temp.dep.constexpr]) */
Analysed<Expression> ExpressionRules::trait_value(Location at,
                                                  TypeTraitKind which,
                                                  CheckedSpan<const Type> types)
{
    Type result = Type::fundamental(FundamentalType::Bool);
    if (which == TypeTraitKind::ArrayRank)
        result = Type::fundamental(context.size_type());
    bool dependent = false;
    for (Type type : types)
        dependent = dependent || type.is_instantiation_dependent();
    if (dependent)
        return new (context) TypeTraitExpression(at, result, 0, which, types);
    const TraitRow &shape = trait_row(which);
    if (which == TypeTraitKind::IsConstructible && types.size() == 1 &&
        within_incomplete_class(types[0]))
        return context.not_yet(at, "class.mem",
                               "constructing a member template's "
                               "specialization within the enclosing class");
    if (types.size() < shape.arity ||
        (types.size() != shape.arity && !shape.variadic))
        return context.ill_formed(at, "ext:clang_type_traits",
                                  "type trait requires {} arguments; have {}",
                                  common::Int128{shape.arity},
                                  common::Int128{types.size()});
    if (which == TypeTraitKind::IsSame)
        return new (context)
            TypeTraitExpression(at, result, types[0] == types[1], which, types);
    if (shape.answer == TraitAnswer::Relation) {
        auto related = type_relation(at, which, types);
        if (!related)
            return related.failure();
        return new (context) TypeTraitExpression(
            at, result, static_cast<uint32_t>(*related), which, types);
    }
    if (auto required = required_class(which, types[0])) {
        if (Checked made = TemplateRules(context).complete(*required); !made)
            return made.failure();
        Type c = Type::of_class(*required);
        if (!c.is_complete()) {
            /* (an array's class is named alone, by the traits of it) */
            Type named = types[0];
            if (shape.completeness == Completeness::Element)
                named = c;
            Failed failed = context.ill_formed(
                at, "ext:clang_type_traits",
                "incomplete type '{}' used in type trait expression", named);
            context.note(required->where(), "forward declaration of '{}'", c);
            return failed;
        }
    }
    if (which == TypeTraitKind::IsNothrowDestructible)
        if (auto c = without_extents(types[0]).element.unqualified().as_class())
            if (auto unknown = destruction(context, *c).unknown)
                return exception_unknown(at, *unknown);
    if (shape.answer == TraitAnswer::ClassQuery) {
        auto held = class_query(at, which, types[0]);
        if (!held)
            return held.failure();
        return new (context) TypeTraitExpression(
            at, result, static_cast<uint32_t>(*held), which, types);
    }
    return new (context) TypeTraitExpression(
        at, result, static_cast<uint32_t>(answer(context, which, types[0])),
        which, types);
}

/* [ext:clang_type_traits] __is_lvalue_expr(expression) and
   __is_rvalue_expr(expression): the expression's value category
   ([basic.lval]); clang's rvalue is a prvalue, so an xvalue is neither */
Analysed<Expression> ExpressionRules::value_category_trait(
    ClangTypeTraitExpression written, SyntaxElement keyword, bool lvalue,
    const ScratchFrame<SyntaxElement> &argument, uint32_t arguments)
{
    if (arguments != 1 || syntax::trait_argument_type_id(argument[0]))
        return context.not_yet(written, "ext:clang_type_traits",
                               "this form of the value category traits");
    Restore<uint32_t> operand_of(context.unevaluated, context.unevaluated + 1);
    auto operand = expression(argument[0]);
    if (!operand)
        return operand.failure();
    if (operand->is_type_dependent() || operand->is_value_dependent())
        return context.not_yet(written, "temp.dep.constexpr",
                               "a value category trait of a dependent "
                               "expression");
    bool answer = operand->category() == ValueCategory::Prvalue;
    if (lvalue)
        answer = operand->category() == ValueCategory::Lvalue;
    return Expression(new (context) LiteralExpression(
        context.location(keyword), Type::fundamental(FundamentalType::Bool),
        uint64_t{answer}, LiteralCategory::Integer));
}

/* [meta.unary.prop.query] extent: __array_extent(T, N), the number of
   elements of the Nth dimension of the array type T (0: none, a dimension
   of unknown bound or no array), a std::size_t */
Analysed<Expression> ExpressionRules::array_extent(
    ClangTypeTraitExpression written, SyntaxElement keyword,
    const ScratchFrame<SyntaxElement> &argument, uint32_t arguments)
{
    SyntaxElement id;
    if (arguments == 2)
        id = syntax::trait_argument_type_id(argument[0]);
    if (!id || syntax::trait_argument_type_id(argument[1]))
        return context.not_yet(written, "ext:clang_type_traits",
                               "this form of __array_extent");
    auto type = DeclarationRules(context).type_id(id);
    if (!type)
        return type.failure();
    auto operand = expression(argument[1]);
    if (!operand)
        return operand.failure();
    if (operand->is_type_dependent())
        return context.not_yet(written, "temp.dep.constexpr",
                               "__array_extent with a type-dependent "
                               "dimension");
    return extent_value(context.location(keyword), *type, *operand);
}

Analysed<Expression> ExpressionRules::extent_value(Location at, Type type,
                                                   Expression dimension)
{
    Type size = Type::fundamental(context.size_type());
    bool dependent =
        type.is_instantiation_dependent() || dimension.is_value_dependent();
    Expression written = dimension;
    if (!dependent) {
        InitializationRules initialization(context);
        auto prvalue = initialization.pointer_value(dimension);
        if (!prvalue)
            return prvalue.failure();
        written = *prvalue;
    }
    if (!written.type().is_integral())
        return context.not_yet(at, "ext:clang_type_traits",
                               "__array_extent with a dimension that is not "
                               "an integer");
    if (dependent) {
        std::array<Type, 1> types{type};
        return Expression(new (context) TypeTraitExpression(
            at, size, 0, TypeTraitKind::ArrayExtent,
            {types.data(), types.size()}, written));
    }
    auto value = InitializationRules(context).constant_value(written);
    if (!value)
        return value.failure();
    if (!*value)
        return context.not_yet(at, "ext:clang_type_traits",
                               "__array_extent with a dimension that is not "
                               "constant");
    common::Int128 index =
        context.integer_of(**value, written.type().representation());
    if (index < 0)
        return context.not_yet(at, "ext:clang_type_traits",
                               "__array_extent with a negative dimension");
    uint64_t extent = 0;
    Type of = type;
    for (common::Int128 i = 0; of.as_array(); i++) {
        auto array = *of.as_array();
        if (i == index) {
            if (array.has_bound())
                extent = array.bound();
            break;
        }
        of = array.element();
    }
    return Expression(new (context) LiteralExpression(
        at, size, extent, LiteralCategory::Integer));
}

/* clang: "type trait requires N argument(s); have M argument(s)" */
Failed ExpressionRules::wrong_arity(SyntaxElement keyword, uint32_t arity,
                                    uint32_t given)
{
    const char *required = "arguments";
    if (arity == 1)
        required = "argument";
    const char *had = "arguments";
    if (given == 1)
        had = "argument";
    return context.ill_formed(keyword, "ext:clang_type_traits",
                              "type trait requires {} {}; have {} {}",
                              common::Int128{arity}, required,
                              common::Int128{given}, had);
}

} // namespace cplusplus::sema2
