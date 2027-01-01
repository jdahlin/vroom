/*
 * expression-nodes.h: expressions that make themselves.  A node's
 * constructor builds its record; operator new(size_t, Context &) gives it
 * a staging slot of the context; the node converts to Expression, which
 * appends the record to the table.  A rule writes
 *
 *     return new (context) BinaryExpression(at, op, l, r, type);
 *
 * (`at` the syntax written or a Location)
 *
 * and Context keeps no factory per kind.  A node is never kept: the
 * slot is reused (a ring of Context::staged_nodes, so a node's operands
 * may make their own in its new-initializer).
 */
#pragma once

#include "staged-node.h"

namespace cplusplus::sema
{

/* what every node shares: its context and its record */
class ExpressionNode : public StagedNode
{
  protected:
    /* `at`: a Location, or the syntax written, located through the
       context operator new recorded */
    template <class At>
    // `context` is operator new's, kept: NOLINTNEXTLINE(cppcoreguidelines-pro-type-member-init)
    ExpressionNode(At at, Type type, ValueCategory category,
                   ExpressionKind kind,
                   const Storage::ExpressionRecord::Payload &payload)
        : context(header_context(this)), record({.type = type.stored(),
                                                 .category = category,
                                                 .kind = kind,
                                                 .where = place(at),
                                                 .payload = payload})
    {
    }

    /* the record's type, once the context can make it */
    void typed(Type type)
    {
        record.type = type.stored();
    }
    Type pointer_to(Type pointee) const
    {
        return context->pointer_to(pointee);
    }
    /* [expr.call]/14: a call's type and value category, of a function
       returning `result` */
    void returns(Type result);
    /* the context the node is made in */
    Context &made_in() const
    {
        return *context;
    }

  private:
    static Location place(Location at)
    {
        return at;
    }
    /* the syntax written: a SyntaxRef, a SyntaxElement or a view */
    template <class Written> Location place(Written at) const
    {
        return context->location(at);
    }
    friend class Expression;
    Context *context;

  protected:
    /* (after `context`, which its initializer reads) */
    Storage::ExpressionRecord record;
};
/* [expr.mul] to [expr.or]: `left` op `right`, a prvalue of `result` */
struct BinaryExpression : ExpressionNode {
    template <class At>
    BinaryExpression(At at, BinaryOperator op, Expression left,
                     Expression right, Type result)
        : ExpressionNode(
              at, result, ValueCategory::Prvalue, ExpressionKind::Binary,
              {.binary = {
                   .left = left.index(), .right = right.index(), .op = op}})
    {
    }
    /* [expr.spaceship]: `left` <=> `right`, as an integer: -1, 0 or 1, or
       `unordered` */
    template <class At>
    BinaryExpression(At at, Expression left, Expression right, Type result,
                     int8_t unordered)
        : BinaryExpression(at, BinaryOperator::ThreeWay, left, right, result)
    {
        record.payload.binary.unordered = unordered;
    }
};

/* [expr.log.and]/1, [expr.log.or]/1: `left` && `right` (else ||), of
   two bool prvalues, "The result is a bool" prvalue */
struct LogicalExpression : ExpressionNode {
    template <class At>
    LogicalExpression(At at, bool and_, Expression left, Expression right)
        : ExpressionNode(at, Type::fundamental(FundamentalType::Bool),
                         ValueCategory::Prvalue, ExpressionKind::Logical,
                         {.sequenced = {.left = left.index(),
                                        .right = right.index(),
                                        .and_ = and_}})
    {
    }
};

/* [expr.comma]/1: "The type and value of the result are the type and
   value of the right operand; the result is of the same value category
   as its right operand" */
struct CommaResult : ExpressionNode {
    template <class At>
    CommaResult(At at, Expression left, Expression right, bool of_size = false)
        : ExpressionNode(at, right.type(), right.category(),
                         ExpressionKind::Comma,
                         {.sequenced = {.left = left.index(),
                                        .right = right.index(),
                                        .of_size = of_size}})
    {
    }
};

/* [expr.post.incr]/1: "The value of a postfix ++ expression is the value
   of its operand", whose object `assignment` then modifies */
struct PostIncrementExpression : ExpressionNode {
    template <class At>
    PostIncrementExpression(At at, Expression assignment)
        : ExpressionNode(at, assignment.type().loaded_type(),
                         ValueCategory::Prvalue, ExpressionKind::PostIncrement,
                         {.unary = {.glvalue = assignment.index()}})
    {
    }
};

/* [expr.cond]: `condition` ? `if_true` : `if_false`, of the type `result`
   and `category`, which the operands are already (but for a
   throw-expression, [expr.cond]/2.1, and the cv-qualifiers of class
   prvalues).  [ext:gnu_conditional_omitted]: `common`, evaluated first and
   once, which the condition and `if_true` are made of */
struct ConditionalChoice : ExpressionNode {
    template <class At>
    ConditionalChoice(At at, Expression condition, Expression if_true,
                      Expression if_false, Type result, ValueCategory category,
                      Optional<Expression> common = {})
        : ExpressionNode(at, result, category, ExpressionKind::Conditional,
                         {.choice = {.condition = condition.index(),
                                     .if_true = if_true.index(),
                                     .if_false = if_false.index()}})
    {
        if (common) {
            record.payload.choice.common = common->index();
            record.payload.choice.omitted = true;
        }
    }
};

/* [expr.unary.op]/7-/10: op `operand`, a prvalue of `result` */
struct UnaryExpression : ExpressionNode {
    template <class At>
    UnaryExpression(At at, UnaryOperator op, Expression operand, Type result,
                    ValueCategory category = ValueCategory::Prvalue)
        : ExpressionNode(
              at, result, category, ExpressionKind::Unary,
              {.unary_operation = {.operand = operand.index(), .op = op}})
    {
    }
};

/* [expr.unary.op]/3: &operand, "a prvalue of type 'pointer to T'" */
struct AddressOf : ExpressionNode {
    template <class At>
    AddressOf(At at, Expression operand)
        : ExpressionNode(at, operand.type(), ValueCategory::Prvalue,
                         ExpressionKind::AddressOf,
                         {.unary = {.glvalue = operand.index()}})
    {
        typed(pointer_to(operand.type()));
    }
};

/* [expr.unary.op]/1: *operand, an lvalue of type `object` */
struct Indirection : ExpressionNode {
    template <class At>
    Indirection(At at, Expression operand, Type object,
                ValueCategory category = ValueCategory::Lvalue)
        : ExpressionNode(at, object, category, ExpressionKind::Indirection,
                         {.unary = {.glvalue = operand.index()}})
    {
    }
};

/* [lex.literal]: a literal's value, a prvalue of `result` */
struct LiteralExpression : ExpressionNode {
    template <class At>
    LiteralExpression(At at, Type result, ConstantValue value,
                      LiteralCategory category)
        : ExpressionNode(
              at, result, ValueCategory::Prvalue, ExpressionKind::Literal,
              {.literal = {.low = 0, .high = 0, .category = category}})
    {
        uint64_t kept = made_in().kept_constant(result, value);
        record.payload.literal.low = static_cast<uint32_t>(kept);
        record.payload.literal.high = static_cast<uint32_t>(kept >> 32);
    }
    /* ... of a value that is not negative */
    template <class At>
    LiteralExpression(At at, Type result, uint64_t value,
                      LiteralCategory category)
        : LiteralExpression(at, result, ConstantValue::of(value), category)
    {
    }
};

/* [lex.string]: a string-literal, an lvalue of its array type */
struct StringLiteralExpression : ExpressionNode {
    template <class At>
    StringLiteralExpression(At at, Type array, StringUnits units)
        : ExpressionNode(at, array, ValueCategory::Lvalue,
                         ExpressionKind::StringLiteral, {.string = units})
    {
    }
};

/* a type trait's `value`, of `trait` asked about `arguments` (one or two
   types), a prvalue of `result` */
struct TypeTraitExpression : ExpressionNode {
    template <class At>
    TypeTraitExpression(At at, Type result, uint32_t value, TypeTraitKind trait,
                        CheckedSpan<const Type> arguments,
                        Optional<Expression> operand = none_value)
        : ExpressionNode(at, result, ValueCategory::Prvalue,
                         ExpressionKind::TypeTrait,
                         {.type_trait = {.value = value}})
    {
        record.payload.type_trait.record =
            made_in().asked(trait, arguments, operand);
    }
};

/* [expr.unary.noexcept]: noexcept(operand), `value`, a prvalue of
   `result` */
struct NoexceptResult : ExpressionNode {
    template <class At>
    NoexceptResult(At at, Type result, Expression operand, bool value)
        : ExpressionNode(
              at, result, ValueCategory::Prvalue, ExpressionKind::Noexcept,
              {.noexcept_ = {.operand = operand.index(), .value = value}})
    {
    }
};

/* [impl.clang]: __builtin_constant_p(operand), `value` where nothing more
   is known of the operand than here, a prvalue of `result` */
struct ConstantProbeNode : ExpressionNode {
    template <class At>
    ConstantProbeNode(At at, Type result, Expression operand, bool value)
        : ExpressionNode(
              at, result, ValueCategory::Prvalue, ExpressionKind::ConstantProbe,
              {.noexcept_ = {.operand = operand.index(), .value = value}})
    {
    }
};

/* [ext:clang_bit_cast]: __builtin_bit_cast(to, operand) */
struct BitCastNode : ExpressionNode {
    template <class At>
    BitCastNode(At at, Type to, Expression operand)
        : ExpressionNode(at, to, ValueCategory::Prvalue,
                         ExpressionKind::BitCast,
                         {.unary = {.glvalue = operand.index()}})
    {
    }
};

/* [ext:gnu_offsetof]: `offset`, of `result`, the place in bytes of the
   subobject `designated` in its DeclaredValue */
struct OffsetOfNode : ExpressionNode {
    template <class At>
    OffsetOfNode(At at, Type result, Expression designated, uint64_t offset)
        : ExpressionNode(
              at, result, ValueCategory::Prvalue, ExpressionKind::OffsetOf,
              {.evaluated = {.invocation = designated.index(),
                             .low = static_cast<uint32_t>(offset),
                             .high = static_cast<uint32_t>(offset >> 32)}})
    {
    }
};

/* [expr.const]/13: the value the immediate invocation `call` came to */
struct ConstantResult : ExpressionNode {
    ConstantResult(Expression call, ConstantValue value)
        : ExpressionNode(
              call.where(), call.type(), call.category(),
              ExpressionKind::Constant,
              {.evaluated = {.invocation = call.index(), .low = 0, .high = 0}})
    {
        hold(call.type(), value);
    }
    /* [temp.param]/8: a non-type template-parameter's argument, `value`
       the address of (a subobject of) what `named` names */
    ConstantResult(Expression named, Type type, ValueCategory category,
                   ConstantValue value)
        : ConstantResult(named, ConstantValue{})
    {
        typed(type);
        record.category = category;
        hold(type, value);
    }

    /* (a glvalue's is its address) */
    void hold(Type type, ConstantValue value)
    {
        uint64_t kept = value.low;
        if (record.category == ValueCategory::Prvalue)
            kept = made_in().kept_constant(type, value);
        record.payload.evaluated.low = static_cast<uint32_t>(kept);
        record.payload.evaluated.high = static_cast<uint32_t>(kept >> 32);
    }
};

/* [expr.prim.id.unqual]/2: an enumerator's name, a prvalue of its type */
struct EnumeratorName : ExpressionNode {
    template <class At>
    EnumeratorName(At at, Enumerator enumerator)
        : ExpressionNode(at, enumerator.type(), ValueCategory::Prvalue,
                         ExpressionKind::Enumerator,
                         {.name = {.declaration = enumerator.index()}})
    {
    }
};

/* [expr.prim.id.unqual]/2: a variable's name, an lvalue; [expr.type]/1:
   "If an expression initially has the type 'reference to T', the type is
   adjusted to T prior to any further analysis" (a reference names its
   object) */
struct VariableName : ExpressionNode {
    template <class At>
    VariableName(At at, Variable variable)
        : ExpressionNode(at, referred(variable.type()), ValueCategory::Lvalue,
                         ExpressionKind::Name,
                         {.name = {.declaration = variable.index()}})
    {
    }
    /* ... which is of the type `as` where it is named */
    template <class At>
    VariableName(At at, Variable variable, Type as)
        : ExpressionNode(at, as, ValueCategory::Lvalue, ExpressionKind::Name,
                         {.name = {.declaration = variable.index()}})
    {
    }
    static Type referred(Type type)
    {
        /* ([temp.variadic]/5: a function parameter pack's name is of its
           pattern's type) */
        if (auto pattern = type.as_pack_expansion())
            type = *pattern;
        if (auto reference = type.as_reference())
            return reference->referred();
        return type;
    }
};

/* [expr.prim.id.unqual]/2: a function's name, an lvalue of its type */
struct FunctionName : ExpressionNode {
    template <class At>
    FunctionName(At at, Function function)
        : ExpressionNode(at, function.return_type(), ValueCategory::Lvalue,
                         ExpressionKind::Name,
                         {.name = {.declaration = function.index()}})
    {
        typed(made_in().type_of(function));
    }
};

/* [conv.lval]/1: the prvalue of a glvalue's value; "If T is a non-class
   type, the type of the prvalue is the cv-unqualified version of T" (a
   class type's copy is refused before) */
struct LvalueToRvalue : ExpressionNode {
    explicit LvalueToRvalue(Expression glvalue);
};

/* [class.copy.ctor]/14.1: "if the member is an array, each element is
   direct-initialized with the corresponding subobject of x": of one whose
   elements are copied as their bytes, the array's */
struct ArrayValue : ExpressionNode {
    explicit ArrayValue(Expression array)
        : ExpressionNode(array.where(), array.type(), ValueCategory::Prvalue,
                         ExpressionKind::LvalueToRvalue,
                         {.lvalue_to_rvalue = {.glvalue = array.index()}})
    {
    }
};

/* [class.copy.ctor]/14.1: the element of `array`, an array glvalue, at the
   index of the elementwise loop `up` loops around this one */
struct ArrayElementNode : ExpressionNode {
    ArrayElementNode(Expression array, uint32_t up)
        : ExpressionNode(array.where(), array.type().as_array()->element(),
                         array.category(), ExpressionKind::ArrayElement,
                         {.element = {.array = array.index(), .up = up}})
    {
    }
};

/* the dimensions of an array type, and so the elementwise loops a copy or
   assignment of one takes */
inline uint32_t dimensions_of(Type type)
{
    uint32_t count = 0;
    while (auto array = type.as_array()) {
        type = array->element();
        count++;
    }
    return count;
}

/* the element of the array `glvalue` that `loops` elementwise loops, one a
   dimension, index, after `level` of them */
inline Expression element_at_depth(Context &context, Expression glvalue,
                                   uint32_t level, uint32_t loops)
{
    for (uint32_t i = 0; i < level; i++)
        glvalue = new (context) ArrayElementNode(glvalue, loops - 1 - i);
    return glvalue;
}

/* [class.copy.assign]/12: `body` for each element of `array` in order */
struct ElementwiseNode : ExpressionNode {
    ElementwiseNode(Expression array, Expression body)
        : ExpressionNode(
              array.where(), Type::fundamental(FundamentalType::Void),
              ValueCategory::Prvalue, ExpressionKind::Elementwise,
              {.sequenced = {.left = array.index(), .right = body.index()}})
    {
    }
};

/* [class.inhctor.init]/1: the parameter `object` names, itself the
   parameter it initializes */
struct ForwardedNode : ExpressionNode {
    explicit ForwardedNode(Expression object)
        : ExpressionNode(object.where(), object.type().unqualified(),
                         ValueCategory::Prvalue, ExpressionKind::Forwarded,
                         {.unary = {.glvalue = object.index()}})
    {
    }
};

/* [conv]: `prvalue` converted to `to` by `conversion`, a prvalue; a cast's
   conversion is written at the cast only for a reinterpret_cast
   ([expr.const]/5.15's note points there; another's faults are its
   operand's) */
struct ConversionExpression : ExpressionNode {
    ConversionExpression(Expression prvalue, Type to, ConversionKind conversion,
                         WrittenCast written = WrittenCast::Implicit)
        : ExpressionNode(prvalue.where(), to, ValueCategory::Prvalue,
                         ExpressionKind::Conversion,
                         {.conversion = {.prvalue = prvalue.index(),
                                         .conversion = conversion,
                                         .written = written}})
    {
    }
    template <class At>
    ConversionExpression(At at, Expression prvalue, Type to,
                         ConversionKind conversion, WrittenCast written)
        : ConversionExpression(prvalue, to, conversion, written)
    {
        if (written == WrittenCast::Reinterpret ||
            conversion == ConversionKind::Pointer ||
            conversion == ConversionKind::PointerFromVoid ||
            conversion == ConversionKind::IntegralToPointer ||
            conversion == ConversionKind::PointerToIntegral)
            record.where = made_in().location(at);
    }
};

/* [expr.static.cast]/2-/4, [expr.const.cast]/4, [expr.reinterpret.cast]/11:
   a cast to a reference type of a glvalue: what `conversion` makes of its
   address, as a glvalue of type `to` */
struct GlvalueCast : ExpressionNode {
    GlvalueCast(Location at, Expression glvalue, Type to,
                ValueCategory category, ConversionKind conversion,
                WrittenCast written)
        : ExpressionNode(at, to, category, ExpressionKind::Conversion,
                         {.conversion = {.prvalue = glvalue.index(),
                                         .conversion = conversion,
                                         .written = written}})
    {
    }
};

/* [expr.ass]: `object` (a modifiable lvalue) given `value`, of E1 op= E2
   by `compound`; `operand` the right operand's prvalue */
struct AssignmentExpression : ExpressionNode {
    template <class At>
    AssignmentExpression(At at, Expression object, Expression operand,
                         Expression value, Optional<BinaryOperator> compound,
                         Optional<Type> named = none_value,
                         bool is_increment = false)
        /* (`named`: the lvalue's type where it is not the object's: ++a of
           an atomic a is of the value's; `is_increment`: written ++E or
           --E) */
        : ExpressionNode(
              at, named.value_or(object.type()), ValueCategory::Lvalue,
              ExpressionKind::Assignment,
              {.assignment = {.object = object.index(),
                              .value = value.index(),
                              .operand = operand.index(),
                              .op = BinaryOperator::Add,
                              .compound = static_cast<bool>(compound),
                              .is_increment = is_increment}})
    {
        if (compound)
            record.payload.assignment.op = *compound;
    }
};

/* [meta.trans.other] declval: an operand of a type and category alone, as
   a trait's hypothetical expression has ([meta.unary.prop]/8) */
struct DeclaredValue : ExpressionNode {
    template <class At>
    DeclaredValue(At at, Type result, ValueCategory category,
                  CoroutineValue which = {})
        : ExpressionNode(at, result, category, ExpressionKind::Assigned,
                         {.coroutine = which})
    {
    }
};

/* E1's value inside E1 op= E2's value, a prvalue of `result` */
struct AssignedValue : ExpressionNode {
    template <class At>
    AssignedValue(At at, Type result)
        : ExpressionNode(at, result, ValueCategory::Prvalue,
                         ExpressionKind::Assigned, {.coroutine = {}})
    {
    }
};

/* [expr.call]: `function` called with `arguments`, each converted */
struct CallExpression : ExpressionNode {
    template <class At>
    CallExpression(At at, Function function,
                   const ScratchFrame<Expression> &arguments,
                   bool assignment = false, bool qualified = false)
        : ExpressionNode(at, function.return_type(), ValueCategory::Prvalue,
                         ExpressionKind::Call,
                         {.call = {.function = function.index()}})
    {
        returns(function.return_type());
        /* (a static member's: named by a qualified-id) */
        record.qualified_call = qualified;
        record.right_first = assignment;
        record.payload.call.arguments = made_in().listed(arguments.span());
    }
    void set_omissible_allocation()
    {
        record.implicit_construction = true;
    }
};

/* [ext:microsoft_declspec]: `object`'s property, subscripted by
   `indices` (PropertyRules in expression/property.cpp) */
struct PropertyNode : ExpressionNode {
    template <class At>
    PropertyNode(At at, Property property, Expression object,
                 const ScratchFrame<Expression> &indices)
        : ExpressionNode(
              at, property.type(), ValueCategory::Lvalue,
              ExpressionKind::Property,
              {.property = {.operands = {}, .property = property.index()}})
    {
        ScratchFrame<Expression> all(made_in().scratch);
        all.append(object);
        for (Expression index : indices)
            all.append(index);
        record.payload.property.operands = made_in().listed(all.span());
    }
};

/* [expr.call]/2: a call of the non-static member function `function` for
   the object `object_pointer` points to, its arguments converted */
struct MemberCall : ExpressionNode {
    template <class At>
    MemberCall(At at, Function function, Expression object_pointer,
               const ScratchFrame<Expression> &arguments,
               bool qualified = false, bool assignment = false)
        : ExpressionNode(at, function.return_type(), ValueCategory::Prvalue,
                         ExpressionKind::MemberCall,
                         {.call = {.function = function.index()}})
    {
        returns(function.return_type());
        /* (the object's pointer first, then the arguments: one run) */
        ScratchFrame<Expression> all(made_in().scratch);
        all.append(object_pointer);
        for (Expression argument : arguments)
            all.append(argument);
        record.payload.call.arguments = made_in().listed(all.span());
        record.qualified_call = qualified;
        record.right_first = assignment;
    }
};

/* [expr.call]/1: a call through `callee`, a prvalue of function pointer
   type, its arguments converted; [expr.call]/14 as of a call of a named
   function, of the function type `callee` points to */
struct IndirectCall : ExpressionNode {
    template <class At>
    IndirectCall(At at, Expression callee,
                 const ScratchFrame<Expression> &arguments)
        : ExpressionNode(at, callee.type(), ValueCategory::Prvalue,
                         ExpressionKind::IndirectCall,
                         {.call_through = {.callee = callee.index()}})
    {
        /* (a function or block pointer's, or the function E1.*E2
           designates) */
        Type function = callee.type();
        if (auto pointer = function.as_pointer())
            function = pointer->pointee();
        else if (auto block = function.as_block_pointer())
            function = *block;
        returns(function.as_function_type()->return_type());
        record.payload.call_through.arguments =
            made_in().listed(arguments.span());
    }
};

/* [dcl.init]/8: a value-initialized object of a class or array type */
struct ValueInitialized : ExpressionNode {
    template <class At>
    ValueInitialized(At at, Type type)
        : ExpressionNode(at, type, ValueCategory::Prvalue,
                         ExpressionKind::ValueInitialize, {})
    {
    }
};

/* [expr.prim.this]/2: `this`, a prvalue of type `pointer` */
struct ThisPointer : ExpressionNode {
    template <class At>
    ThisPointer(At at, Type pointer)
        : ExpressionNode(at, pointer, ValueCategory::Prvalue,
                         ExpressionKind::This, {})
    {
    }
};

/* [expr.ref]/6.2: `member` of the object `object` designates, of `result`
   and `category` (written E1->E2 when `arrow`) */
struct DataMemberAccess : ExpressionNode {
    template <class At>
    DataMemberAccess(At at, Expression object, DataMember member, Type result,
                     ValueCategory category, bool arrow)
        : ExpressionNode(at, result, category, ExpressionKind::Member,
                         {.member = {.object = object.index(),
                                     .member = member.index(),
                                     .arrow = arrow}})
    {
    }
};

/* [expr.unary.op]/3: &C::member, of the pointer-to-member type
   `pointer` */
struct MemberAddress : ExpressionNode {
    template <class At>
    MemberAddress(At at, Declaration member, Type pointer)
        : ExpressionNode(at, pointer, ValueCategory::Prvalue,
                         ExpressionKind::MemberAddress,
                         {.name = {.declaration = member.index()}})
    {
    }
};

/* [expr.mptr.oper]/2: `object`.*`pointer`, of `result` and `category`
   (written E1->*E2 when `arrow`) */
struct MemberPointerAccess : ExpressionNode {
    template <class At>
    MemberPointerAccess(At at, Expression object, Expression pointer,
                        Type result, ValueCategory category, bool arrow)
        : ExpressionNode(at, result, category,
                         ExpressionKind::MemberPointerAccess,
                         {.sequenced = {.left = object.index(),
                                        .right = pointer.index(),
                                        .arrow = arrow}})
    {
    }
};

/* [expr.sizeof], [expr.alignof]: `value`, of type `result`, measured of
   `operand` (unevaluated) or of the type-id's `measured` */
struct SizeOf : ExpressionNode {
    static constexpr uint64_t limit =
        Storage::ExpressionRecord::Measured::limit;
    template <class At>
    SizeOf(At at, Type result, uint64_t value, bool alignof_,
           Optional<Expression> operand, Type measured, bool vendor = false)
        : ExpressionNode(
              at, result, ValueCategory::Prvalue, ExpressionKind::SizeOf,
              {.measured = {.low = static_cast<uint32_t>(value),
                            .of = {.type = measured.stored()},
                            .high = static_cast<uint32_t>(value >> 32),
                            .alignof_ = alignof_,
                            .of_expression = static_cast<bool>(operand),
                            .vendor = vendor}})
    {
        if (operand)
            record.payload.measured.of.operand = operand->index();
    }
};

/* [ext:clang_vla] the bound `bound` of a variable length array, evaluated
   where its type is written and kept for the sizes of it */
struct VariableBoundNode : ExpressionNode {
    template <class At>
    VariableBoundNode(At at, Expression bound)
        : ExpressionNode(at, Type::fundamental(FundamentalType::Void),
                         ValueCategory::Prvalue, ExpressionKind::VariableBound,
                         {.unary = {.glvalue = bound.index()}})
    {
    }
};

/* [ext:clang_vla] sizeof of a variably sized `measured`, its bounds
   evaluated before: the bytes of one at run time, of `result` */
struct VariableSizeNode : ExpressionNode {
    template <class At>
    VariableSizeNode(At at, Type result, Type measured)
        : ExpressionNode(at, result, ValueCategory::Prvalue,
                         ExpressionKind::VariableSize,
                         {.measured = {.low = 0,
                                       .of = {.type = measured.stored()},
                                       .alignof_ = false,
                                       .of_expression = false}})
    {
    }
};

/* [expr.sizeof]/5: the elements of a pack counted, at instantiation: a
   template parameter pack's `measured`, or a function parameter pack's or
   non-type template parameter pack's name `operand` */
struct PackCount : SizeOf {
    template <class At>
    PackCount(At at, Type result, Optional<Expression> operand, Type measured)
        : SizeOf(at, result, 0, false, operand, measured)
    {
        record.payload.measured.pack = true;
    }
    /* `pattern`, its pack one of `count` elements */
    template <class At>
    PackCount(At at, Expression pattern, uint32_t count)
        : SizeOf(at, pattern.type(), count, false, pattern.measured_operand(),
                 pattern.measured_type())
    {
        record.payload.measured.pack = true;
        record.payload.measured.counted = true;
    }
    /* of a pack of `elements`, expansions among them */
    template <class At>
    PackCount(At at, Type result, SpecializationIndex elements)
        : PackCount(at, result, none_value, result)
    {
        record.payload.measured.of.elements = elements;
        record.payload.measured.captured = true;
    }
};

/* [class.ctor]/2, [dcl.init]/17.6.2: the constructor `constructor` of
   class `of` called with `arguments`, each converted, for the object the
   prvalue initializes */
struct Construction : ExpressionNode {
    template <class At>
    Construction(At at, Function constructor, Class of,
                 const ScratchFrame<Expression> &arguments,
                 bool implicit = false)
        : ExpressionNode(at, Type::of_class(of), ValueCategory::Prvalue,
                         ExpressionKind::Construct,
                         {.call = {.function = constructor.index()}})
    {
        record.payload.call.arguments = made_in().listed(arguments.span());
        record.implicit_construction = implicit;
    }
};

/* [dcl.init.aggr]: the aggregate `of` initialized member by member by
   `elements` (one a non-static data member, in order) */
struct AggregateInitialization : ExpressionNode {
    template <class At>
    AggregateInitialization(At at, Class of,
                            const ScratchFrame<Expression> &elements,
                            bool parenthesized = false)
        : ExpressionNode(at, Type::of_class(of), ValueCategory::Prvalue,
                         ExpressionKind::Aggregate,
                         {.call = {.function = of.index()}})
    {
        record.payload.call.arguments = made_in().listed(elements.span());
        record.parenthesized_aggregate = parenthesized;
    }
    /* [dcl.init.aggr]/5: a union's, of the one member it initializes
       (declaration(), in place of the class) */
    template <class At>
    AggregateInitialization(At at, Class of, DataMember member,
                            const ScratchFrame<Expression> &elements,
                            bool parenthesized = false)
        : AggregateInitialization(at, of, elements, parenthesized)
    {
        record.payload.call.function = member.index();
    }
};

/* [expr.prim.lambda]: a lambda-expression of closure type `of` in a
   template */
struct LambdaNode : ExpressionNode {
    template <class At>
    LambdaNode(At at, Class of)
        : ExpressionNode(at, Type::placeholder(), ValueCategory::Prvalue,
                         ExpressionKind::Lambda,
                         {.call = {.function = of.index()}})
    {
        typed(made_in().dependent_type());
    }
};

/* [ext:clang_blocks]: a block literal of type `block`, with what the closure
   object `closure` captures */
struct BlockLiteralNode : ExpressionNode {
    BlockLiteralNode(Location at, Expression closure, Type block)
        : ExpressionNode(at, block, ValueCategory::Prvalue,
                         ExpressionKind::BlockLiteral,
                         {.unary = {.glvalue = closure.index()}})
    {
    }
};

/* [dcl.init.aggr]: an array of type `array` initialized element by element
   by `elements`, the last one every element from its place on */
struct ArrayInitialization : ExpressionNode {
    template <class At>
    ArrayInitialization(At at, Type array,
                        const ScratchFrame<Expression> &elements,
                        bool parenthesized = false)
        : ExpressionNode(at, array, ValueCategory::Prvalue,
                         ExpressionKind::Aggregate, {.call = {}})
    {
        record.payload.call.arguments = made_in().listed(elements.span());
        record.parenthesized_aggregate = parenthesized;
    }
};

/* [ext:gnu_vector_size]: a vector of `type`, its lanes initialized
   by `lanes`, prvalues of its element type; the lanes after them 0 */
struct VectorInitialization : ExpressionNode {
    template <class At>
    VectorInitialization(At at, Type type,
                         const ScratchFrame<Expression> &lanes)
        : ExpressionNode(at, type, ValueCategory::Prvalue,
                         ExpressionKind::Aggregate, {.call = {}})
    {
        record.payload.call.arguments = made_in().listed(lanes.span());
    }
};

/* [ext:gnu_complex]: a complex value of `type` from `parts`, prvalues of
   its parts' type: the real part, then the imaginary; a part not given is
   zero */
struct ComplexInitialization : ExpressionNode {
    template <class At>
    ComplexInitialization(At at, Type type,
                          const ScratchFrame<Expression> &parts)
        : ExpressionNode(at, type, ValueCategory::Prvalue,
                         ExpressionKind::Aggregate, {.call = {}})
    {
        record.payload.call.arguments = made_in().listed(parts.span());
    }
};

/* [ext:gnu_vector_size]: lane `index` of `vector`, a glvalue whose
   cv-qualification and category it has */
struct VectorElementNode : ExpressionNode {
    template <class At>
    VectorElementNode(At at, Expression vector, Expression index, Type element)
        : ExpressionNode(
              at, element, vector.category(), ExpressionKind::VectorElement,
              {.sequenced = {.left = vector.index(), .right = index.index()}})
    {
    }
};

/* [ext:gnu_vector_size]: `op` of `operands`, a prvalue of `result` */
struct VectorOperationNode : ExpressionNode {
    template <class At>
    VectorOperationNode(At at, VectorOperator op, Type result,
                        CheckedSpan<const Expression> operands)
        : ExpressionNode(at, result, ValueCategory::Prvalue,
                         ExpressionKind::VectorOperation,
                         {.vector = {.op = op}})
    {
        record.payload.vector.operands = made_in().listed(operands);
    }
};

/* [dcl.init.string], [class.copy.ctor]/14.1: an array of type `array`
   that is given the elements of the array `glvalue` designates (of a
   string-literal shorter than it: then zeros) */
struct ArrayCopy : ExpressionNode {
    ArrayCopy(Expression glvalue, Type array)
        : ExpressionNode(glvalue.where(), array, ValueCategory::Prvalue,
                         ExpressionKind::LvalueToRvalue,
                         {.lvalue_to_rvalue = {.glvalue = glvalue.index()}})
    {
    }
};

/* [dcl.init]/1: a braced-init-list of `clauses`, analysed and not yet
   given to an object */
struct BracedListNode : ExpressionNode {
    template <class At>
    BracedListNode(At at, const ScratchFrame<Expression> &clauses)
        : ExpressionNode(at, Type::fundamental(FundamentalType::Void),
                         ValueCategory::Prvalue, ExpressionKind::BracedList,
                         {.call = {}})
    {
        for (Expression clause : clauses)
            if (clause.is_type_dependent())
                typed(made_in().dependent_type());
        record.payload.call.arguments = made_in().listed(clauses.span());
    }
};

/* [expr.await]/4: "The await-expression has the same type and value
   category as the await-resume expression.", `parts`: o, await-ready,
   await-suspend and await-resume, then the address of the handle
   await-suspend returns, if it does (it contains await-suspend) */
struct AwaitNode : ExpressionNode {
    AwaitNode(Location at, const ScratchFrame<Expression> &parts)
        : ExpressionNode(at, parts[3].type(), parts[3].category(),
                         ExpressionKind::Await, {.call = {}})
    {
        record.payload.call.arguments = made_in().listed(parts.span());
    }
};

/* [dcl.init.aggr]/3.1: `clause` for the element `element` designates */
struct DesignatedNode : ExpressionNode {
    template <class At>
    DesignatedNode(At at, Expression clause, DesignatedElement element)
        : ExpressionNode(
              at, clause.type(), clause.category(), ExpressionKind::Designated,
              {.designated = {.clause = clause.index(), .element = element}})
    {
    }
};

/* [class.derived]/2: the base class subobject of class `base` of the
   object the glvalue `derived` designates, of its category and cv */
struct BaseSubobject : ExpressionNode {
    /* `direct`: the direct base of a class that has it as a virtual base
       too */
    BaseSubobject(Expression derived, Class base, bool direct = false)
        : ExpressionNode(
              derived.where(),
              Type::of_class(base).qualified(derived.type().qualifiers()),
              derived.category(), ExpressionKind::Conversion,
              {.conversion = {.prvalue = derived.index(),
                              .conversion = ConversionKind::DerivedToBase,
                              .written = WrittenCast::Implicit}})
    {
        if (direct)
            record.payload.conversion.conversion =
                ConversionKind::DerivedToDirectBase;
    }
};

/* [basic.lval]/1.3: an xvalue of the object the lvalue `glvalue`
   designates */
struct XvalueOf : ExpressionNode {
    explicit XvalueOf(Expression glvalue)
        : ExpressionNode(glvalue.where(), glvalue.type(), ValueCategory::Xvalue,
                         ExpressionKind::Conversion,
                         {.conversion = {.prvalue = glvalue.index(),
                                         .conversion = ConversionKind::Identity,
                                         .written = WrittenCast::Implicit}})
    {
    }
};

/* [conv.rval]: the temporary materialization conversion of a prvalue of
   type, an xvalue of its type (or of `type`, more cv-qualified:
   [dcl.init.ref]/5.3) */
struct Materialize : ExpressionNode {
    explicit Materialize(Expression prvalue)
        : Materialize(prvalue, prvalue.type())
    {
    }
    /* ... an object of the prvalue's type, more qualified
       ([dcl.init.ref]/5.4.1) */
    Materialize(Expression prvalue, Type type)
        : ExpressionNode(prvalue.where(), type, ValueCategory::Xvalue,
                         ExpressionKind::Materialize,
                         {.unary = {.glvalue = prvalue.index()}})
    {
    }
};

/* [ext:gnu_statement_expressions]: of `type`, void when the block's last
   statement has no value */
struct StatementExpressionNode : ExpressionNode {
    template <class At>
    StatementExpressionNode(At at, Statement body, Type type, bool dependent)
        : ExpressionNode(
              at, type, ValueCategory::Prvalue,
              ExpressionKind::StatementExpression,
              {.block = {.body = body.index(), .templated = dependent}})
    {
        if (made_in().scope().is_templated())
            record.payload.block.templated = true;
    }
};

/* [ext:gnu_labels_as_values]: of type `void_pointer` */
struct LabelAddressNode : ExpressionNode {
    LabelAddressNode(Location at, Label label, Type void_pointer)
        : ExpressionNode(at, void_pointer, ValueCategory::Prvalue,
                         ExpressionKind::LabelAddress, {.label = label.index()})
    {
    }
};

/* [temp.param]/8: the value of the non-type template parameter
   `parameter`, a prvalue of its type (an lvalue of the type a reference
   refers to, [expr.type]/1, or of const T of a class type T), known at
   instantiation */
struct TemplateParameterValueNode : ExpressionNode {
    template <class At>
    TemplateParameterValueNode(At at, TemplateParameter parameter, Type type)
        : ExpressionNode(at, type, ValueCategory::Prvalue,
                         ExpressionKind::TemplateParameterValue,
                         {.parameter = {.position = parameter.position.packed(),
                                        .reference = static_cast<bool>(
                                            type.as_reference())}})
    {
        if (auto reference = type.as_reference()) {
            typed(reference->referred());
            record.category = ValueCategory::Lvalue;
        } else if (type.as_class()) {
            typed(type.qualified({.const_ = true}));
            record.category = ValueCategory::Lvalue;
        }
    }
};

/* [temp.dep.expr]: an operation of `form` (and `op`, as DependentForm
   says) on `operands`, one of them type-dependent: of `type` when the
   operation says it (a cast's), else of the dependent type */
struct DependentOperationNode : ExpressionNode {
    template <class At>
    DependentOperationNode(At at, DependentForm form, uint8_t op,
                           CheckedSpan<const Expression> operands,
                           Optional<Type> type = none_value,
                           Optional<LookupPoint> written = none_value)
        : ExpressionNode(at, Type::placeholder(), ValueCategory::Prvalue,
                         ExpressionKind::Dependent,
                         {.dependent = {.operands = {},
                                        .form = form,
                                        .op = op,
                                        .scope = {},
                                        .before = {}}})
    {
        if (type)
            typed(*type);
        else
            typed(made_in().dependent_type());
        record.payload.dependent.operands = made_in().listed(operands);
        record.payload.dependent.scope = made_in().scope().index();
        record.payload.dependent.before = made_in().next_declaration();
        if (written) {
            record.payload.dependent.scope = written->scope.index();
            record.payload.dependent.before = written->before;
        }
    }
};

/* [temp.dep.candidate]: the unqualified name `name`, written in `scope`,
   whose meaning in a call waits for the instantiation's arguments */
struct UnresolvedNameNode : ExpressionNode {
    /* ([basic.lookup.argdep]/1: a qualified name, `scope` the namespace or
       class it names, is not looked up by the arguments; `only`: what
       its lookup found, Expression::only_function) */
    template <class At>
    UnresolvedNameNode(At at, Name name, Scope scope, DeclarationIndex before,
                       WrittenQualifier written = {}, bool builtin = false,
                       Optional<Function> only = {})
        : ExpressionNode(at, Type::placeholder(), ValueCategory::Lvalue,
                         ExpressionKind::UnresolvedName,
                         {.unresolved = {.name = name,
                                         .scope = scope.index(),
                                         .written = written,
                                         .builtin = builtin,
                                         .before = before}})
    {
        typed(made_in().dependent_type());
        /* (again: GCC 15 leaves these two of the initializer out) */
        record.payload.unresolved.written = written;
        record.payload.unresolved.builtin = builtin;
        if (only)
            record.payload.unresolved.only = only->index();
    }
    /* [temp.arg.explicit]: a template-id's name, its explicit arguments
       kept as the dependent specialization `specified` of the template
       found */
    template <class At>
    UnresolvedNameNode(At at, Name name, Scope scope, DeclarationIndex before,
                       Type specified, WrittenQualifier written = {})
        : UnresolvedNameNode(at, name, scope, before, written)
    {
        typed(specified);
    }
};

/* [over.over]: the functions and function templates `candidates` of one
   name, `arguments` a template-id's explicit ones (the first
   template's written specialization), `address` when & is written; the
   nested-name-specifier before the name, if it is one a symbol can say */
struct OverloadSetNode : ExpressionNode {
    template <class At>
    OverloadSetNode(
        At at, CheckedSpan<const Declaration> candidates,
        Optional<Type> arguments, bool address, bool dependent,
        WrittenQualifier written = {.levels = WrittenQualifier::Unnamed})
        : ExpressionNode(at, Type::placeholder(), ValueCategory::Lvalue,
                         ExpressionKind::OverloadSet,
                         {.overloads = {.candidates = {},
                                        .arguments = {},
                                        .address = address,
                                        .written = written}})
    {
        record.payload.overloads.candidates = made_in().listed(candidates);
        if (arguments)
            record.payload.overloads.arguments =
                arguments->as_dependent_specialization();
        /* [temp.dep.expr]/3: a template-id of a dependent argument */
        if (dependent)
            typed(made_in().dependent_type());
    }
};

/* [temp.dep.expr]/5: `object`.name or `object`->name, the name a
   DependentName type, its qualifier written one (`object` type-dependent,
   or the qualifier dependent) */
struct DependentMemberNode : ExpressionNode {
    template <class At>
    DependentMemberNode(At at, Expression object, Type named, bool arrow,
                        WrittenQualifier written = {})
        : ExpressionNode(at, Type::placeholder(), ValueCategory::Lvalue,
                         ExpressionKind::DependentMember,
                         {.member_name = {.named = named.stored(),
                                          .object = object.index(),
                                          .written = written,
                                          .arrow = arrow}})
    {
        typed(made_in().dependent_type());
    }
};

/* [temp.dep.expr]/3: Q::name, Q a dependent type: what it names is known
   at instantiation (`named` a DependentName type) */
struct DependentScopeNameNode : ExpressionNode {
    template <class At>
    DependentScopeNameNode(At at, Type named, WrittenQualifier written,
                           WrittenAlias alias = {})
        : ExpressionNode(at, Type::placeholder(), ValueCategory::Lvalue,
                         ExpressionKind::DependentScopeName,
                         {.scoped = {.named = named.stored(),
                                     .written = written,
                                     .alias = {.name = alias.name}}})
    {
        record.payload.scoped.alias_members = alias.members;
        if (alias.template_id) {
            record.payload.scoped.alias.id = *alias.template_id;
            record.payload.scoped.alias_template = true;
        }
        typed(made_in().dependent_type());
    }
    /* a name of a class that depends on nothing, whose lookup found `only`
       and nothing else (Expression::only_function) */
    template <class At>
    DependentScopeNameNode(At at, Type named, WrittenQualifier written,
                           Optional<Function> only, WrittenAlias alias = {})
        : DependentScopeNameNode(at, named, written, alias)
    {
        if (only)
            record.payload.scoped.only = only->index();
    }
};

/* [temp.names]: a variable template's template-id `written` (a dependent
   specialization's type) with a dependent argument, an lvalue of `type`
   (the pattern's, when no argument is in it, else dependent); of a
   concept, a bool prvalue ([temp.names]/8) */
struct VariableTemplateIdNode : ExpressionNode {
    template <class At>
    VariableTemplateIdNode(At at, Type type, Type written,
                           ValueCategory category, WrittenQualifier qualifier)
        : ExpressionNode(
              at, type, category, ExpressionKind::VariableTemplateId,
              {.scoped = {.named = written.stored(), .written = qualifier}})
    {
    }
};

/* [expr.prim.req]: a requires-expression with a dependent requirement,
   satisfied or not at instantiation */
struct RequiresNode : ExpressionNode {
    template <class At>
    RequiresNode(At at, CheckedSpan<const Expression> requirements,
                 FunctionParameters parameters, Scope scope,
                 bool in_signature = false)
        : ExpressionNode(at, Type::fundamental(FundamentalType::Bool),
                         ValueCategory::Prvalue, ExpressionKind::Requires,
                         {.requires_ = {.list = {},
                                        .parameters = parameters.first,
                                        .parameter_count = parameters.count,
                                        .in_signature = in_signature,
                                        .scope = scope.index()}})
    {
        record.payload.requires_.list = made_in().listed(requirements);
    }
};

/* [expr.prim.req]/1: one requirement of a RequiresNode */
struct RequirementNode : ExpressionNode {
    /* a simple or nested one's expression */
    template <class At>
    RequirementNode(At at, RequirementKind kind, Expression expression)
        : ExpressionNode(at, Type::fundamental(FundamentalType::Bool),
                         ValueCategory::Prvalue, ExpressionKind::Requirement,
                         {.requirement = {.expression = expression.index(),
                                          .constraint = {},
                                          .type = {},
                                          .kind = kind,
                                          .noexcept_ = false,
                                          .constrained = false,
                                          .implied = false}})
    {
    }
    /* a type requirement no one wrote: what a constrained alias
       template's use requires */
    struct Implied {
        Type type;
    };
    template <class At>
    RequirementNode(At at, Implied use) : RequirementNode(at, use.type)
    {
        record.payload.requirement.implied = true;
    }
    /* a type requirement's type */
    template <class At>
    RequirementNode(At at, Type type)
        : ExpressionNode(at, Type::fundamental(FundamentalType::Bool),
                         ValueCategory::Prvalue, ExpressionKind::Requirement,
                         {.requirement = {.expression = {},
                                          .constraint = {},
                                          .type = type.stored(),
                                          .kind = RequirementKind::Type,
                                          .noexcept_ = false,
                                          .constrained = false,
                                          .implied = false}})
    {
    }
    /* a compound one's */
    template <class At>
    RequirementNode(At at, Expression expression, bool noexcept_,
                    Optional<Expression> constraint)
        : ExpressionNode(at, Type::fundamental(FundamentalType::Bool),
                         ValueCategory::Prvalue, ExpressionKind::Requirement,
                         {.requirement = {.expression = expression.index(),
                                          .constraint = {},
                                          .type = {},
                                          .kind = RequirementKind::Compound,
                                          .noexcept_ = noexcept_,
                                          .constrained = false,
                                          .implied = false}})
    {
        if (constraint) {
            record.payload.requirement.constraint = constraint->index();
            record.payload.requirement.constrained = true;
        }
    }
};

/* [expr.new]: a pointer of `result` to what `allocation` gives storage for
   and the operands initialize (NewForm says which they are); of a
   dependent one no function is chosen yet */
struct NewNode : ExpressionNode {
    template <class At>
    NewNode(At at, Type result, NewForm form,
            CheckedSpan<const Expression> operands,
            Optional<Function> allocation, Optional<Function> deallocation)
        : ExpressionNode(at, result, ValueCategory::Prvalue,
                         ExpressionKind::New,
                         {.allocating = {.operands = {},
                                         .allocation = {},
                                         .deallocation = {},
                                         .form = form}})
    {
        record.payload.allocating.operands = made_in().listed(operands);
        if (allocation)
            record.payload.allocating.allocation = allocation->index();
        if (deallocation)
            record.payload.allocating.deallocation = deallocation->index();
    }
};

/* [expr.delete]/1: "Its result is of type void" */
struct DeleteNode : ExpressionNode {
    template <class At>
    DeleteNode(At at, Expression operand, Type object, DeleteForm form,
               Optional<Function> deallocation)
        : ExpressionNode(at, Type::fundamental(FundamentalType::Void),
                         ValueCategory::Prvalue, ExpressionKind::Delete,
                         {.deallocating = {.operand = operand.index(),
                                           .deallocation = {},
                                           .object = object.stored(),
                                           .form = form}})
    {
        if (deallocation)
            record.payload.deallocating.deallocation = deallocation->index();
    }
};

/* [expr.prim.id.dtor]: the destructor of `named`, or for a scalar type the
   pseudo-destructor, called for the glvalue `object` */
struct DestructorCall : ExpressionNode {
    template <class At>
    DestructorCall(At at, Expression object, Type named, bool virtual_)
        : ExpressionNode(at, Type::fundamental(FundamentalType::Void),
                         ValueCategory::Prvalue, ExpressionKind::Destroy,
                         {.destroying = {.object = object.index(),
                                         .named = named.stored(),
                                         .virtual_ = virtual_}})
    {
    }
};

/* [expr.throw]/1: "A throw-expression is of type void." */
struct ThrowNode : ExpressionNode {
    template <class At>
    ThrowNode(At at, Optional<Expression> initializer)
        : ExpressionNode(at, Type::fundamental(FundamentalType::Void),
                         ValueCategory::Prvalue, ExpressionKind::Throw,
                         {.throwing = {.operand = {}, .given = false}})
    {
        if (initializer) {
            record.payload.throwing.operand = initializer->index();
            record.payload.throwing.given = true;
        }
    }
};

/* [expr.typeid]/1: "The result of a typeid expression is an lvalue of
   static type const std::type_info" (`information`): of `identified`, or
   of the dynamic type of `object` when `dynamic` (in a template also an
   `object` whose type is dependent); [ext:microsoft_uuidof] `guid`: in a
   template, __uuidof of a dependent operand (`information`: a dependent
   type, as what the specialization finds may be ill-formed) */
struct TypeIdentity : ExpressionNode {
    template <class At>
    TypeIdentity(At at, Type information, Type identified,
                 Optional<Expression> object, bool dynamic, bool guid = false)
        : ExpressionNode(
              at, information, ValueCategory::Lvalue, ExpressionKind::TypeId,
              {.identified = {.type = identified.stored(),
                              .operand = {},
                              .of_expression = static_cast<bool>(object),
                              .evaluated = dynamic,
                              .guid = guid}})
    {
        if (object)
            record.payload.identified.operand = object->index();
    }
};

/* [expr.dynamic.cast]/6: `operand`, a pointer to a polymorphic class or a
   glvalue of one, cast to `result` of `category` by its dynamic type */
struct DynamicCastNode : ExpressionNode {
    template <class At>
    DynamicCastNode(At at, Expression operand, Type result,
                    ValueCategory category)
        : ExpressionNode(at, result, category, ExpressionKind::DynamicCast,
                         {.unary = {.glvalue = operand.index()}})
    {
    }
};

/* [except.handle]/14: the exception object a handler is entered for, an
   lvalue of the handler's type */
struct CaughtObject : ExpressionNode {
    template <class At>
    CaughtObject(At at, Type type)
        : ExpressionNode(at, type, ValueCategory::Lvalue,
                         ExpressionKind::Caught, {})
    {
    }
};

} // namespace cplusplus::sema
