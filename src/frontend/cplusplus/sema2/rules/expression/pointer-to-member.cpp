/*
 * pointer-to-member.cpp: pointers to members: &C::m ([expr.unary.op]/3,
 * /4), the operators .* and ->* ([expr.mptr.oper]), and the operations
 * that bring two of them to their composite pointer type ([expr.type]/3)
 * or cast one ([expr.static.cast]/12, [expr.reinterpret.cast]/10).  Ported
 * from sema/expression/pointer-to-member-operator.cpp and
 * pointer-to-member-conversions.cpp.
 */
#include "../class/special-members.h"
#include "../overload/enable-if.h"
#include "expressions.h"
#include "constant-expression.h"
#include "../basic/qualified-lookup.h"
#include "../class/access.h"
#include "../conversion/standard-conversions.h"
#include "../initialization/initialization.h"
#include "../template/templates.h"
#include "../../context/expression-nodes.h"

namespace cplusplus::sema2
{

/* [expr.unary.op]/4: "A pointer to member is only formed when an explicit
   & is used and its operand is a qualified-id not enclosed in
   parentheses": &C::m of a non-static member m, looked up in the class the
   nested-name-specifier names; none when it is another operand's & */
Analysed<Optional<Expression>>
ExpressionRules::address_of_member(UnaryOperation written)
{
    SyntaxElement operand = syntax::unary_operand(written);
    if (operand.is_token() || !QualifiedId::accepts(operand.kind()))
        return Optional<Expression>();
    QualifiedId id(operand);
    SyntaxElement identifier = id.identifier();
    SyntaxElement unqualified = id.unqualified_id();
    Optional<SimpleTemplateId> template_id;
    if (!identifier && unqualified && !unqualified.is_token() &&
        unqualified.kind() == SyntaxKind::SimpleTemplateId) {
        template_id = SimpleTemplateId(unqualified);
        identifier = template_id->template_id().name();
    }
    ConversionFunctionId conversion =
        syntax::conversion_declarator_id(unqualified);
    if (!identifier && unqualified &&
        (names_function(unqualified) || conversion))
        identifier = unqualified;
    if (!identifier)
        return Optional<Expression>();
    auto named = qualifier(context, id.nested_name_specifier());
    if (!named)
        return named.failure();
    if (named->dependent ||
        named->region->kind() != QualifiedRegion::Kind::Class)
        return Optional<Expression>();
    Class c = *named->region->owner()->as_class();
    Analysed<LookupResult> found = LookupResult();
    if (conversion) {
        auto type = DeclarationRules(context).conversion_type(conversion);
        if (!type)
            return type.failure();
        /* [over.over]: beside a template that converts to it too, the
           target chooses */
        if (has_conversion_template(c))
            return context.not_yet(identifier, "over.over",
                                   "the address of a conversion function "
                                   "beside conversion function templates");
        found = conversion_lookup(context.location(identifier), c, *type);
    } else {
        found = QualifiedNameRules(context).lookup(
            *named->region, context.name(identifier), identifier);
    }
    if (!found)
        return found.failure();
    Location at = context.location(written);
    if (!template_id)
        return member_address(at, context.location(identifier), *found, c);
    bool of_object = false;
    for (Declaration d : *found)
        if (auto t = d.as_template(); t && t->pattern())
            if (auto f = t->pattern()->as_function())
                of_object = of_object || f->object_class();
    if (!of_object)
        return Optional<Expression>();
    auto set = overload_set(*template_id, *found, template_id, at);
    if (!set)
        return set.failure();
    return Optional<Expression>(*set);
}

bool ExpressionRules::has_conversion_template(Class c)
{
    bool found = false;
    for (Declaration d :
         context.lookup_in(c.members(), Name::conversion_function()))
        found = found || d.as_template();
    return found;
}

/* &C::m of what the lookup `found` in C; none when it is no non-static
   member */
Analysed<Optional<Expression>>
ExpressionRules::member_address(Location at, Location name,
                                const LookupResult &found, Class naming)
{
    uint32_t functions = 0;
    bool of_object = false;
    for (Declaration d : found) {
        functions++;
        if (auto f = d.as_function())
            of_object = of_object || f->object_class();
        else if (auto t = d.as_template())
            if (auto pattern = t->pattern())
                if (auto of = pattern->as_function())
                    of_object = of_object || of->object_class();
    }
    Optional<Declaration> first = found.first();
    if (!first)
        return Optional<Expression>();
    if (auto member = first->as_data_member()) {
        if (Checked checked =
                AccessRules(context).accessible(name, *member, naming);
            !checked)
            return checked.failure();
        /* [class.bit]/3: "there are no pointers to bit-fields" and no
           address of one, /3's first sentence */
        if (member->bit_width())
            return context.ill_formed(at, "class.bit",
                                      "address of bit-field requested");
        /* [dcl.mptr]/3: "A pointer to member shall not point to ... a
           member with reference type" */
        if (member->type().as_reference())
            return context.ill_formed(at, "dcl.mptr",
                                      "cannot form a pointer-to-member to "
                                      "member '{}' of reference type '{}'",
                                      member->name(), member->type());
        return Optional<Expression>(pointer_to(at, *member));
    }
    if (!of_object)
        return Optional<Expression>();
    /* [over.over]: chosen by what the address initializes */
    auto function = first->as_function();
    if (functions != 1 || !function) {
        ScratchFrame<Declaration> candidates(context.scratch);
        for (Declaration d : found)
            candidates.append(d);
        return Optional<Expression>(new (context) OverloadSetNode(
            at, candidates.span(), none_value, true, false));
    }
    /* [expr.prim.id]/4 (clang's words) */
    TemplateRules templates(context);
    auto satisfied = templates.satisfies(*function, name);
    if (!satisfied)
        return satisfied.failure();
    if (!*satisfied)
        return unsatisfied(name, *function);
    if (Checked checked =
            AccessRules(context).accessible(name, *function, naming);
        !checked)
        return checked.failure();
    if (Checked usable = not_deleted(name, *function); !usable)
        return usable.failure();
    if (Checked checked = EnableIfRules(context).addressable(at, *function);
        !checked)
        return checked.failure();
    /* [expr.const]/13: an immediate function's address waits */
    if (function->constexpr_kind() == ConstexprKind::Consteval)
        return context.not_yet(at, "expr.const",
                               "a pointer to a consteval member function");
    if (Checked known = templates.exception_needed(*function); !known)
        return known.failure();
    if (function->parameters().exception_state() != ExceptionState::Known)
        return exception_unknown(name, *function);
    if (Checked defined = templates.use(*function, at); !defined)
        return defined.failure();
    return Optional<Expression>(pointer_to(at, *function));
}

/* [expr.unary.op]/3: "If the operand is a qualified-id naming a non-static
   or variant member m of some class C with type T, the result has type
   “pointer to member of class C of type T” and is a prvalue designating
   C::m.": C the class m is a member of, not the one the qualifier names */
Expression ExpressionRules::pointer_to(Location at, Declaration member)
{
    Class c = member.scope().owner()->as_class()->enclosing_named();
    Optional<Type> type;
    if (auto data = member.as_data_member()) {
        type = data->type();
    } else {
        type = context.type_of(*member.as_function());
        /* (of a trivial assignment, which fails at nothing) */
        (void)SpecialMemberRules(context).define_addressed(
            *member.as_function());
    }
    return new (context) MemberAddress(
        at, member, context.member_pointer_to(Type::of_class(c), *type));
}

Analysed<Expression>
ExpressionRules::pointer_to_member_operation(PointerToMemberOperation written)
{
    auto parts = written.binary();
    bool arrow = parts.op().is(PreprocessingOpOrPunc::ArrowStar);
    auto left = expression(parts.left());
    if (!left)
        return left.failure();
    auto right = expression(parts.right());
    if (!right)
        return right.failure();
    if (auto dependent =
            dependent_operation(parts.op(), DependentForm::MemberPointer,
                                static_cast<uint8_t>(arrow), *left, *right))
        return *dependent;
    return member_pointer_values(context.location(parts.op()), arrow, *left,
                                 *right);
}

/*
 * [expr.mptr.oper]/2: "The binary operator .* binds its second operand,
 * which shall be of type “pointer to member of T” to its first operand,
 * which shall be a glvalue of class T or of a class of which T is an
 * unambiguous and accessible base class.  The result is an object or a
 * function of the type specified by the second operand."  /3: "The
 * expression E1->*E2 is converted into the equivalent form (*(E1)).*E2."
 */
Analysed<Expression> ExpressionRules::member_pointer_values(Location at,
                                                            bool arrow,
                                                            Expression left,
                                                            Expression right)
{
    const char *spelling = ".*";
    if (arrow)
        spelling = "->*";
    /* [over.match.oper]/1: ->* may be an operator function, .* not
       ([over.oper]/3) */
    if (arrow && (overloadable(left) || overloadable(right))) {
        auto called = overloaded_operator(at, PreprocessingOpOrPunc::ArrowStar,
                                          left, right);
        if (!called)
            return called.failure();
        if (*called)
            return **called;
        if (Checked converted = built_in_converted(
                at, PreprocessingOpOrPunc::ArrowStar, left, right);
            !converted)
            return converted.failure();
    }
    InitializationRules initialization(context);
    if (right.type().as_class())
        return context.not_yet(at, "expr.mptr.oper",
                               "a right operand of class type");
    auto pointer = initialization.pointer_value(right);
    if (!pointer)
        return pointer.failure();
    auto to = pointer->type().as_member_pointer();
    if (!to)
        return context.ill_formed(at, "expr.mptr.oper",
                                  "right hand operand to {} has non-pointer-"
                                  "to-member type '{}'",
                                  spelling, right.type());
    Expression object = left;
    if (arrow) {
        auto address = initialization.pointer_value(left);
        if (!address)
            return address.failure();
        auto type = address->type().as_pointer();
        if (!type || !type->pointee().as_class())
            return incompatible_object(at, spelling, true, to->type(),
                                       left.type());
        object = new (context) Indirection(at, *address, type->pointee());
    } else if (!left.type().as_class()) {
        return incompatible_object(at, spelling, false, to->type(),
                                   left.type());
    } else if (left.is_prvalue()) {
        /* [basic.lval]/7: "the temporary materialization conversion is
           applied to convert the expression to an xvalue" */
        object = new (context) Materialize(left);
    }
    /* (the class the pointer names, complete or not, needs no conversion;
       CWG1340) */
    Class u = *object.type().as_class();
    auto t = to->class_type().as_class();
    if (!t)
        return context.not_yet(at, "expr.mptr.oper",
                               "a pointer to member of no class");
    if (!(Declaration(u) == Declaration(*t))) {
        if (Checked made = TemplateRules(context).complete(object.type());
            !made)
            return made.failure();
        if (!u.derives_from(*t))
            return incompatible_object(at, spelling, arrow, to->type(),
                                       left.type());
        if (Checked checked = initialization.base_conversion(at, u, *t);
            !checked)
            return checked.failure();
        object = new (context) BaseSubobject(object, *t);
    }
    CvQualifiers cv = object.type().qualifiers();
    auto function = to->member_type().as_function_type();
    if (!function) {
        /* /5, [expr.ref]/6.2: the object's and the member's cv-qualifiers
           together (Note 1: a mutable member's too); /6: "an lvalue if the
           first operand is an lvalue and an xvalue otherwise" */
        ValueCategory category = ValueCategory::Xvalue;
        if (object.is_lvalue())
            category = ValueCategory::Lvalue;
        return new (context) MemberPointerAccess(
            at, object, *pointer, context.qualified(to->member_type(), cv),
            category);
    }
    /* /5: the restrictions on cv-qualification of [expr.ref]: an object
       more cv-qualified than the function's has no such call */
    FunctionQualifiers of = function->qualifiers();
    const char *dropped = "";
    if (cv.const_ && !of.cv.const_)
        dropped = "const";
    else if (cv.volatile_ && !of.cv.volatile_)
        dropped = "volatile";
    if (*dropped != '\0')
        return context.ill_formed(at, "expr.mptr.oper",
                                  "call to pointer to member function of type "
                                  "'{}' drops '{}' qualifier",
                                  to->member_type(), dropped);
    /* /6: "In a .* expression whose object expression is an rvalue, the
       program is ill-formed if the second operand is a pointer to member
       function whose ref-qualifier is &, unless its cv-qualifier-seq is
       const.  In a .* expression whose object expression is an lvalue,
       the program is ill-formed if the second operand is a pointer to
       member function whose ref-qualifier is &&." */
    if (of.ref == RefQualifier::Lvalue && !object.is_lvalue() &&
        (!of.cv.const_ || of.cv.volatile_))
        return context.ill_formed(at, "expr.mptr.oper",
                                  "pointer-to-member function type '{}' can "
                                  "only be called on an lvalue",
                                  to->type());
    if (of.ref == RefQualifier::Rvalue && object.is_lvalue())
        return context.ill_formed(at, "expr.mptr.oper",
                                  "pointer-to-member function type '{}' can "
                                  "only be called on an rvalue",
                                  to->type());
    return new (context) MemberPointerAccess(
        at, object, *pointer, to->member_type(), ValueCategory::Prvalue);
}

/* /6: "If the result of .* or ->* is a function, then that result can be
   used only as the operand for the function call operator ()."
   ([impl.clang]'s message) */
Checked ExpressionRules::not_member_function(Expression e)
{
    if (e.kind() != ExpressionKind::MemberPointerAccess ||
        !e.type().as_function_type())
        return done;
    return context.ill_formed(e.where(), "expr.mptr.oper",
                              "reference to non-static member function must "
                              "be called");
}

/* clang: "left hand operand to .* must be a class compatible with the
   right hand operand, but is 'S'" */
Failed ExpressionRules::incompatible_object(Location at, const char *spelling,
                                            bool arrow, Type pointer,
                                            Type object)
{
    const char *what = "a class";
    if (arrow)
        what = "a pointer to class";
    (void)pointer;
    return context.ill_formed(at, "expr.mptr.oper",
                              "left hand operand to {} must be {} compatible "
                              "with the right hand operand, but is '{}'",
                              spelling, what, object);
}

/*
 * [expr.type]/3: the composite pointer type of two operands one of which
 * is a pointer to member: the other's when it is a null pointer constant;
 * else a pointer to member of the more derived of the two classes, of the
 * cv-combined member type, or of the potentially-throwing function type.
 * None when there is none; `left` and `right` converted to it.
 */
Analysed<Optional<Type>>
ExpressionRules::composite_member_pointer(Location at, Expression &left,
                                          Expression &right)
{
    Type x = left.type().unqualified();
    Type y = right.type().unqualified();
    Optional<Type> composite;
    auto a = x.as_member_pointer();
    auto b = y.as_member_pointer();
    if (a && right.is_null_pointer_constant()) {
        composite = x;
    } else if (b && left.is_null_pointer_constant()) {
        composite = y;
    } else if (a && b) {
        Optional<Type> class_ = common_class(a->class_type(), b->class_type());
        if (!class_)
            return Optional<Type>();
        Type u = a->member_type();
        Type v = b->member_type();
        auto f = u.as_function_type();
        auto g = v.as_function_type();
        if (u == v) {
            composite = context.member_pointer_to(*class_, u);
        } else if (f && g) {
            /* one of them noexcept, the other the same but for that */
            if (f->is_noexcept() &&
                context.pointer_to_throwing(*f) == context.pointer_to(v))
                composite = context.member_pointer_to(*class_, v);
            else if (g->is_noexcept() &&
                     context.pointer_to_throwing(*g) == context.pointer_to(u))
                composite = context.member_pointer_to(*class_, u);
        } else if (!f && !g) {
            if (u.as_array() || v.as_array())
                return context.not_yet(at, "expr.type",
                                       "a composite pointer type of members "
                                       "of array type");
            Type p =
                context.member_pointer_to(*class_, u.qualified(v.qualifiers()));
            if (u.unqualified() == v.unqualified())
                composite = p;
            else if (u.as_pointer() && v.as_pointer())
                return context.not_yet(at, "expr.type",
                                       "a composite pointer type of members "
                                       "of distinct pointer types");
        }
    }
    if (!composite)
        return composite;
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Variable, .place = at});
    auto l = initialization.copy_initialize(*composite, left);
    if (!l)
        return l.failure();
    auto r = initialization.copy_initialize(*composite, right);
    if (!r)
        return r.failure();
    left = *l;
    right = *r;
    return composite;
}

/* the more derived of two reference-related classes ([dcl.init.ref]/4) */
Optional<Type> ExpressionRules::common_class(Type a, Type b)
{
    if (a == b)
        return a;
    auto c = a.as_class();
    auto d = b.as_class();
    if (!c || !d)
        return none_value;
    if (d->derives_from(*c))
        return b;
    if (c->derives_from(*d))
        return a;
    return none_value;
}

/* [expr.eq]/4: == and != of pointers to members brought to their composite
   pointer type; no other binary operator takes one ([expr.rel]/2) */
Analysed<Expression>
ExpressionRules::member_pointer_comparison(Location at, BinaryOperator op,
                                           Expression left, Expression right)
{
    if (op != BinaryOperator::Equal && op != BinaryOperator::NotEqual)
        return invalid_operands(at, left, right);
    Expression a = left;
    Expression b = right;
    auto composite = composite_member_pointer(at, a, b);
    if (!composite)
        return composite.failure();
    if (!*composite)
        return invalid_operands(at, left, right);
    return new (context) BinaryExpression(
        at, op, a, b, Type::fundamental(FundamentalType::Bool));
}

/* whether a cast from `from` to `to` keeps the member's cv-qualifiers
   ([expr.static.cast]/12's cv2, [expr.reinterpret.cast]/2) */
static bool keeps_qualifiers(MemberPointerType from, MemberPointerType to)
{
    if (from.to_function() || from.member_type().as_array() ||
        to.member_type().as_array())
        return true;
    CvQualifiers a = from.member_type().qualifiers();
    CvQualifiers b = to.member_type().qualifiers();
    return (!a.const_ || b.const_) && (!a.volatile_ || b.volatile_);
}

/* a cast of the prvalue `value` to the pointer-to-member type `result`:
   an implicit conversion ([expr.static.cast]/4), the reverse of
   [conv.mem]/2's (/12), or a reinterpret_cast's ([expr.reinterpret.cast]/2,
   /10) */
Analysed<Expression> ExpressionRules::member_pointer_cast(Location at,
                                                          Type result,
                                                          Expression value,
                                                          WrittenCast kinds)
{
    MemberPointerType to = *result.as_member_pointer();
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Variable, .place = at});
    auto from = value.type().unqualified().as_member_pointer();
    bool by_static = kinds != WrittenCast::Reinterpret;
    /* [expr.cast]/4: a static_cast alone asks for the base's access */
    bool accessible = kinds == WrittenCast::Static;
    if (from && from->type() == result)
        return new (context) ConversionExpression(
            at, value, result, ConversionKind::Identity, kinds);
    if (by_static) {
        if (from)
            if (auto c = to.class_type().as_class())
                if (Checked made =
                        TemplateRules(context).complete(to.class_type());
                    !made)
                    return made.failure();
        auto classified = ConversionRules(context).classify_member_pointer(
            value, value.type(), result);
        if (!classified)
            return classified.failure();
        if (*classified &&
            (*classified)->operation == ConversionKind::MemberOfBase &&
            !accessible) {
            if (Checked checked = initialization.member_base_conversion(
                    at, *from->class_type().as_class(),
                    *to.class_type().as_class(), false);
                !checked)
                return checked.failure();
            return new (context) ConversionExpression(
                at, value, result, ConversionKind::MemberOfBase, kinds);
        }
        if (*classified) {
            auto converted = initialization.copy_initialize(result, value);
            if (!converted)
                return converted.failure();
            return new (context) ConversionExpression(
                at, *converted, result, ConversionKind::Identity, kinds);
        }
    }
    if (!from)
        return no_cast(at, kinds, value, result);
    if (!keeps_qualifiers(*from, to))
        return context.not_yet(at, "expr.const.cast",
                               "a cast of a pointer to member that casts "
                               "away constness");
    auto derived = from->class_type().as_class();
    auto base = to.class_type().as_class();
    /* [expr.static.cast]/12: from a derived class's to a base class's, the
       members' types the same but for added cv-qualifiers */
    if (by_static && derived && base && derived->derives_from(*base) &&
        (from->member_type() == to.member_type() ||
         (!from->to_function() && !to.to_function() &&
          !from->member_type().as_array() && !to.member_type().as_array() &&
          from->member_type().unqualified() ==
              to.member_type().unqualified()))) {
        if (Checked checked = initialization.member_base_conversion(
                at, *derived, *base, accessible);
            !checked)
            return checked.failure();
        return new (context) ConversionExpression(
            at, value, result, ConversionKind::MemberOfDerived, kinds);
    }
    /* [expr.reinterpret.cast]/10: "if T1 and T2 are both function types or
       both object types" */
    if (kinds == WrittenCast::Static || from->to_function() != to.to_function())
        return no_cast(at, kinds, value, result);
    return new (context) ConversionExpression(
        at, value, result, ConversionKind::Identity, WrittenCast::Reinterpret);
}

} // namespace cplusplus::sema2
