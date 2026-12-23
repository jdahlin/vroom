/*
 * mangling-expression.cpp: [abi:expressions]: the expressions of a
 * function template's signature and constraints, those that
 * context/encodable.h accepts.
 *
 * What the analysis put in and no one wrote (an implicit conversion, a
 * temporary object) is not encoded, nor are parentheses: "the encoding is
 * of the expression as it appears in the source".
 */
#include "mangling.h"
#include "../model/type-trait.h"

#include "common/fail.h"

#include <bit>

namespace cplusplus::sema2
{

itanium::OperatorName operator_of(BinaryOperator op)
{
    static constexpr auto names = std::to_array<itanium::OperatorName>({
        itanium::OperatorName::MlMultiply,
        itanium::OperatorName::DvDivide,
        itanium::OperatorName::RmRemainder,
        itanium::OperatorName::PlPlus,
        itanium::OperatorName::MiMinus,
        itanium::OperatorName::LsLeftShift,
        itanium::OperatorName::RsRightShift,
        itanium::OperatorName::LtLess,
        itanium::OperatorName::GtGreater,
        itanium::OperatorName::LeLessEqual,
        itanium::OperatorName::GeGreaterEqual,
        itanium::OperatorName::EqEqual,
        itanium::OperatorName::NeNotEqual,
        itanium::OperatorName::AnBitwiseAnd,
        itanium::OperatorName::EoExclusiveOr,
        itanium::OperatorName::OrBitwiseOr,
    });
    return names[static_cast<uint32_t>(op)];
}

itanium::OperatorName operator_of(UnaryOperator op)
{
    static constexpr auto names = std::to_array<itanium::OperatorName>({
        itanium::OperatorName::PsUnaryPlus,
        itanium::OperatorName::NgNegate,
        itanium::OperatorName::NtLogicalNot,
        itanium::OperatorName::CoComplement,
    });
    return names[static_cast<uint32_t>(op)];
}

/* a compound assignment's, of its BinaryOperator */
static itanium::OperatorName assignment_of(uint8_t op)
{
    static constexpr auto names = std::to_array<itanium::OperatorName>({
        itanium::OperatorName::MLMultiplyAssign,
        itanium::OperatorName::DVDivideAssign,
        itanium::OperatorName::RMRemainderAssign,
        itanium::OperatorName::PLPlusAssign,
        itanium::OperatorName::MIMinusAssign,
        itanium::OperatorName::LSLeftShiftAssign,
        itanium::OperatorName::RSRightShiftAssign,
        itanium::OperatorName::None,
        itanium::OperatorName::None,
        itanium::OperatorName::None,
        itanium::OperatorName::None,
        itanium::OperatorName::None,
        itanium::OperatorName::None,
        itanium::OperatorName::ANAndAssign,
        itanium::OperatorName::EOExclusiveOrAssign,
        itanium::OperatorName::OROrAssign,
    });
    return names[op];
}

static itanium::OperatorName logical_of(bool is_and)
{
    if (is_and)
        return itanium::OperatorName::AaLogicalAnd;
    return itanium::OperatorName::OoLogicalOr;
}

void Mangler::operands(Expression e)
{
    for (Expression operand : e.operands())
        expression(operand);
}

/*
 * [abi:expressions]:
 *
 *     <expr-primary> ::= L <type> <value number> E
 *                    ::= L <type> <value float> E
 *                    ::= L <string type> E
 *                    ::= L <nullptr type> E
 *
 * "Floating-point literals are encoded using a fixed-length lowercase
 * hexadecimal string corresponding to the internal representation"
 */
void Mangler::literal(Expression e)
{
    if (e.literal_category() == LiteralCategory::Floating) {
        floating(e.type().unqualified(), e.value());
        return;
    }
    /* "::= cv <type> _ <expression>* E  # type (expr-list), conversion with
       other than one argument" */
    if (e.literal_category() == LiteralCategory::Initialized) {
        writer.write(itanium::Terminal::CvCast);
        type(e.type());
        writer.write(itanium::Terminal::Underscore);
        writer.write(itanium::Terminal::EEnd);
        return;
    }
    if (e.literal_category() == LiteralCategory::Pointer) {
        writer.write(itanium::Terminal::LExprPrimary);
        writer.write(itanium::Builtin::StdNullptrT);
        writer.write(itanium::Terminal::EEnd);
        return;
    }
    expr_primary(e.type(), e.value());
}

void Mangler::floating(Type of, ConstantValue value)
{
    writer.write(itanium::Terminal::LExprPrimary);
    type(of);
    FundamentalType which = of.fundamental_type();
    /* (the model keeps a float as the double of its value) */
    if (which == FundamentalType::Float) {
        writer.hexadecimal(std::bit_cast<uint32_t>(static_cast<float>(
                               std::bit_cast<double>(value.low))),
                           8);
    } else if (which == FundamentalType::Double) {
        writer.hexadecimal(value.low, 16);
    } else {
        /* the bytes of the target's format, the most significant first */
        std::array<uint8_t, 16> bytes{};
        context.write_floating(value, which, bytes.data());
        uint64_t low = 0, high = 0;
        memcpy(&low, bytes.data(), sizeof low);
        memcpy(&high, bytes.data() + 8, sizeof high);
        switch (context.float_format(which)) {
        case common::FloatFormat::Binary16:
        case common::FloatFormat::BFloat16:
            writer.hexadecimal(low, 4);
            break;
        case common::FloatFormat::X87Extended:
            writer.hexadecimal(high, 4);
            writer.hexadecimal(low, 16);
            break;
        case common::FloatFormat::Binary64:
            writer.hexadecimal(low, 16);
            break;
        default:
            writer.hexadecimal(high, 16);
            writer.hexadecimal(low, 16);
            break;
        }
    }
    writer.write(itanium::Terminal::EEnd);
}

/* [abi:expressions]: "<expr-primary> ::= L <mangled-name> E", an external
   name; a requires-expression's parameter is its <function-param> */
void Mangler::entity_reference(Declaration named)
{
    if (auto variable = named.as_variable()) {
        if (requirement_parameter(*variable))
            return;
        if (variable->scope().kind() == ScopeKind::FunctionParameters) {
            function_parameter(*variable);
            return;
        }
    }
    writer.write(itanium::Terminal::LZExternalName);
    if (named.has_c_language_linkage())
        source_name(named.name());
    else
        encoding(named);
    writer.write(itanium::Terminal::EEnd);
}

/*
 * [abi:mangle.function-param]:
 *
 *     <function-param> ::= fp <top-level CV-qualifiers> _
 *                      ::= fp <top-level CV-qualifiers> <parameter-2 non-negative number> _
 *                      ::= fL <L-1 non-negative number> p <top-level CV-qualifiers> _
 *
 * (after the last one's, <parameter-2 non-negative number> _ of a second or
 * later parameter)
 *
 * [impl.clang]: L counts from the function's own prototype scope: a
 * requires-expression's in a template-head, before the function's type,
 * is fL0p, in a trailing requires-clause fp
 */
bool Mangler::requirement_parameter(Variable variable)
{
    uint32_t outwards = 0;
    for (uint32_t i = requirements.size(); i > 0; i--, outwards++) {
        Expression requires_ = requirements[i - 1];
        if (!(variable.scope() == requires_.requirement_scope()))
            continue;
        uint32_t position = 0;
        for (Parameter parameter :
             context.parameter_list(requires_.requirement_parameters())) {
            position++;
            if (!parameter.name || !(*parameter.name == variable.name()))
                continue;
            uint32_t level = outwards;
            if (in_template_head)
                level++;
            parameter_number(level, position - 1, parameter.type);
            return true;
        }
    }
    return false;
}

/* a parameter of the function template whose signature is written, by its
   name there (an instantiated member template's expressions name its
   class template's parameters); [impl.clang]: L is one in the type of
   another parameter, and counts the requires-expressions around */
void Mangler::function_parameter(Variable variable)
{
    uint32_t level = requirements.size();
    if (level == 0 && in_parameters)
        level = 1;
    uint32_t position = 0;
    if (signature_of && prototypes == 0)
        for (Parameter parameter : signature_of->parameters()) {
            if (parameter.name && *parameter.name == variable.name()) {
                parameter_number(level, position, parameter.type);
                return;
            }
            position++;
        }
    context.not_yet(variable.where(), "abi:mangle.function-param",
                    "a parameter of a function type in a signature");
}

void Mangler::parameter_number(uint32_t level, uint32_t position, Type type)
{
    if (level == 0) {
        writer.write(itanium::Terminal::FpFunctionParam);
    } else {
        writer.write(itanium::Terminal::FLOuterFunctionParam);
        writer.number(level - 1);
        writer.write(itanium::Terminal::PParameterOfLevel);
    }
    CvQualifiers cv = type.qualifiers();
    if (cv.unaligned_) {
        writer.write(itanium::Terminal::UVendorQualifier);
        writer.source_name("__unaligned");
    }
    if (cv.restrict_)
        writer.write(itanium::Terminal::RRestrictQualifier);
    if (cv.volatile_)
        writer.write(itanium::Terminal::VVolatileQualifier);
    if (cv.const_)
        writer.write(itanium::Terminal::KConstQualifier);
    writer.ordinal_underscore(position);
}

/*
 * [abi:expressions]:
 *
 *     <unresolved-name> ::= [gs] <base-unresolved-name>
 *                       ::= sr <unresolved-type> <base-unresolved-name>
 *                       ::= srN <unresolved-type> <unresolved-qualifier-level>+ E <base-unresolved-name>
 *                       ::= [gs] sr <unresolved-qualifier-level>+ E <base-unresolved-name>
 *     <unresolved-type> ::= <template-param> [ <template-args> ]
 *                       ::= <decltype>
 *                       ::= <substitution>
 *     <unresolved-qualifier-level> ::= <simple-id>
 */
void Mangler::unresolved_scope(Type qualifier, WrittenQualifier before)
{
    /* the innermost type, then the names of its members */
    OwnedArray<Type> members;
    Type innermost = qualifier.unqualified();
    while (auto name = innermost.as_dependent_name()) {
        members.append(innermost);
        innermost = name->qualifier.unqualified();
    }
    if (before.global)
        writer.write(itanium::Terminal::GsGlobalScope);
    writer.write(itanium::Terminal::SrUnresolvedScope);
    bool levels = true;
    /* (a template template-parameter's is an <unresolved-type>) */
    if (auto written = innermost.as_dependent_specialization();
        written &&
        !context.specialization(*written).of().parameter_position()) {
        Specialization s = context.specialization(*written);
        qualifier_levels(s.of().scope(), before.levels);
        source_name(s.of().name());
        written_args(s, 0, before.arguments);
    } else if (auto class_ = innermost.as_class(); class_ && before.levels) {
        qualifier_levels(class_->members(), before.levels);
    } else {
        levels = !members.empty();
        if (levels)
            writer.write(itanium::Terminal::NNestedName);
        type(innermost);
    }
    for (uint32_t i = members.size(); i > 0; i--)
        dependent_unqualified(*members[i - 1].as_dependent_name());
    if (levels)
        writer.write(itanium::Terminal::EEnd);
}

/* the unresolved name of a namespace's member: `region` its scope, the
   levels of it that were written */
void Mangler::written_scope(Scope region, WrittenQualifier written)
{
    if (written.global)
        writer.write(itanium::Terminal::GsGlobalScope);
    if (written.levels == 0)
        return;
    writer.write(itanium::Terminal::SrUnresolvedScope);
    qualifier_levels(region, written.levels);
    writer.write(itanium::Terminal::EEnd);
}

/* [impl.clang]: a concept-id written with a nested-name-specifier,
   [gs] sr <unresolved-qualifier-level>+ E: the `levels` namespaces around
   the concept that were written, outermost first */
void Mangler::qualifier_levels(Scope region, uint8_t levels)
{
    if (levels == 0 || region.is_global())
        return;
    Declaration owner = *region.owner();
    /* (an inline namespace may be left out: written unless fewer levels
       were than would name all the others) */
    if (auto n = owner.as_namespace(); n && n->is_inline()) {
        uint32_t others = 0;
        for (Scope around = owner.scope(); !around.is_global();
             around = around.owner()->scope())
            others++;
        if (levels <= others) {
            qualifier_levels(owner.scope(), levels);
            return;
        }
    }
    qualifier_levels(owner.scope(), static_cast<uint8_t>(levels - 1));
    source_name(owner.name());
    /* (a class template's specialization: "<simple-id> ::= <source-name>
       [ <template-args> ]") */
    if (auto class_ = owner.as_class())
        if (auto specialization = class_->specialization())
            template_args(*specialization);
}

/* "<expression> ::= dt <expression> <unresolved-name>  # expr.name" and
   pt, expr->name; [impl.clang]: of an implicit (*this), dtdefpT */
void Mangler::member_access(Expression object, Name name, bool arrow)
{
    member_object(object, arrow);
    base_unresolved_name(name);
}

void Mangler::dependent_member_access(Expression member)
{
    Type named = member.dependent_named();
    member_object(member.dependent_object(), member.is_dependent_arrow());
    Type qualifier = named.as_dependent_name()->qualifier;
    if (!qualifier.is_placeholder())
        unresolved_scope(qualifier, member.written_qualifier());
    dependent_base_name(named);
}

void Mangler::dependent_base_name(Type named)
{
    auto parts = named.as_dependent_name();
    auto arguments = named.dependent_name_arguments();
    if (parts->name.is_conversion()) {
        /* "on <operator-name>", "<operator-name> ::= cv <type>" */
        writer.write(itanium::Terminal::OnOperatorFunctionId);
        writer.write(itanium::Terminal::CvCast);
        type(arguments->argument_type(0));
        return;
    }
    base_unresolved_name(parts->name);
    if (arguments)
        written_args(*arguments);
}

/* [abi:expressions]: "dt <expression> <unresolved-name>", pt of an arrow,
   the name apart */
void Mangler::member_object(Expression object, bool arrow)
{
    Expression base = object;
    if (arrow && base.kind() == ExpressionKind::Indirection)
        base = base.operand();
    if (arrow)
        writer.write(itanium::OperatorName::PtArrow);
    else
        writer.write(itanium::Terminal::DtMemberAccess);
    uint32_t arguments = callee_arguments;
    callee_arguments = 0;
    expression(base);
    callee_arguments = arguments;
}

/* [abi:expressions]: "<base-unresolved-name> ::= <simple-id>",
   "::= on <operator-name>"; [impl.clang]: the unary operator's name of a
   call with one argument, a member's too, else the binary one's */
void Mangler::base_unresolved_name(Name name)
{
    if (!name.is_operator()) {
        source_name(name);
        return;
    }
    uint32_t operands = 2;
    if (callee_arguments == 1)
        operands = 1;
    writer.write(itanium::Terminal::OnOperatorFunctionId);
    writer.write(operator_name(name, operands));
}

/*
 * "<expression> ::= <binary operator-name> ...", a dependent operation;
 *
 *     <expression> ::= pp_ <expression>      # prefix ++
 *                  ::= mm_ <expression>      # prefix --
 *                  ::= cl <expression>+ E    # call
 *                  ::= cv <type> <expression>
 *                  ::= cv <type> _ <expression>* E
 *                  ::= tl <type> <braced-expression>* E
 *                  ::= sc <type> <expression>
 *                  ::= rc <type> <expression>
 */
void Mangler::dependent(Expression e)
{
    uint8_t op = e.dependent_operator();
    switch (e.dependent_form()) {
    case DependentForm::Binary:
        writer.write(operator_of(static_cast<BinaryOperator>(op)));
        break;
    case DependentForm::Unary:
        if (!names_part(static_cast<UnaryOperator>(op)))
            writer.write(operator_of(static_cast<UnaryOperator>(op)));
        break;
    case DependentForm::AddressOf:
        writer.write(itanium::OperatorName::AdAddressOf);
        break;
    case DependentForm::Indirection:
        writer.write(itanium::OperatorName::DeDereference);
        break;
    case DependentForm::Assignment:
        if (op == 0)
            writer.write(itanium::OperatorName::ASAssign);
        else
            writer.write(assignment_of(static_cast<uint8_t>(op - 1)));
        break;
    case DependentForm::Increment:
        if (op & 1)
            writer.write(itanium::OperatorName::MmDecrement);
        else
            writer.write(itanium::OperatorName::PpIncrement);
        if (!(op & 2))
            writer.write(itanium::Terminal::Underscore);
        break;
    case DependentForm::Logical:
        writer.write(logical_of(op == 1));
        break;
    case DependentForm::Comma:
        writer.write(itanium::OperatorName::CmComma);
        break;
    case DependentForm::MemberPointer:
        if (op == 1)
            writer.write(itanium::OperatorName::PmPointerToMember);
        else
            writer.write(itanium::OperatorName::DsDotStar);
        break;
    case DependentForm::Conditional:
        writer.write(itanium::OperatorName::QuConditional);
        break;
    case DependentForm::Subscript:
        writer.write(itanium::OperatorName::IxSubscript);
        break;
    case DependentForm::Cast:
        written_cast(static_cast<WrittenCast>(op), e.type());
        break;
    case DependentForm::Call:
        writer.write(itanium::OperatorName::ClCall);
        callee_arguments = e.operand_count() - 1;
        for (Expression operand : e.operands()) {
            expression(operand);
            callee_arguments = 0;
        }
        writer.write(itanium::Terminal::EEnd);
        return;
    case DependentForm::Construct:
        if (op != 0) {
            writer.write(itanium::Terminal::TlBracedCast);
            type(e.type());
        } else {
            writer.write(itanium::Terminal::CvCast);
            type(e.type());
            writer.write(itanium::Terminal::Underscore);
        }
        if (op != 0)
            operands(e.operand(0));
        else
            operands(e);
        writer.write(itanium::Terminal::EEnd);
        return;
    /* "<expression> ::= sp <expression>  # expression...", a pack
       expansion */
    case DependentForm::Expansion:
        writer.write(itanium::Terminal::SpPackExpansionExpression);
        break;
    case DependentForm::Fold:
        fold(e);
        return;
    case DependentForm::VaArg:
    case DependentForm::Initialize:
        VBUG("an initialization in a signature");
    }
    operands(e);
}

/*
 *     <expression> ::= fl <binary operator-name> <expression>   # (... operator expression), unary left fold
 *                  ::= fr <binary operator-name> <expression>   # (expression operator ...), unary right fold
 *                  ::= fL <binary operator-name> <expression> <expression>   # (expression operator ... operator expression), binary left fold
 *                  ::= fR <binary operator-name> <expression> <expression>
 */
void Mangler::fold(Expression e)
{
    FoldOperator operation = FoldOperator::unpacked(e.dependent_operator());
    bool binary = e.operand_count() > 1;
    if (binary && operation.left)
        writer.write(itanium::Terminal::FLBinaryLeftFold);
    else if (binary)
        writer.write(itanium::Terminal::FRBinaryRightFold);
    else if (operation.left)
        writer.write(itanium::Terminal::FlLeftFold);
    else
        writer.write(itanium::Terminal::FrRightFold);
    if (operation.form == DependentForm::Logical)
        writer.write(logical_of(operation.op == 1));
    else if (operation.form == DependentForm::Comma)
        writer.write(itanium::OperatorName::CmComma);
    else if (operation.form == DependentForm::Binary)
        writer.write(operator_of(static_cast<BinaryOperator>(operation.op)));
    else if (operation.op == 0)
        writer.write(itanium::OperatorName::ASAssign);
    else
        writer.write(assignment_of(static_cast<uint8_t>(operation.op - 1)));
    /* (as written: a binary left fold's other operand first) */
    if (binary && operation.left)
        expression(e.operand(1));
    expression(e.operand(0));
    if (binary && !operation.left)
        expression(e.operand(1));
}

void Mangler::written_cast(WrittenCast written, Type to)
{
    if (written == WrittenCast::Static)
        writer.write(itanium::Terminal::ScStaticCast);
    else if (written == WrittenCast::Reinterpret)
        writer.write(itanium::Terminal::RcReinterpretCast);
    else if (written == WrittenCast::Const)
        writer.write(itanium::Terminal::CcConstCast);
    else
        writer.write(itanium::Terminal::CvCast);
    /* ([impl.clang]: the type of the expression, no reference) */
    if (auto reference = to.as_reference())
        type(reference->referred());
    else
        type(to);
}

/*
 * [impl.clang]: a requires-expression, which the ABI's grammar does not
 * have yet: rq, or rQ with its parameters' types and _, then each
 * requirement and E.  A requirement is X, its expression, N of a noexcept
 * one and R with its type-constraint; T with its type; or Q with its
 * constraint-expression.
 */
void Mangler::requires_expression(Expression e)
{
    ParameterList parameters =
        context.parameter_list(e.requirement_parameters());
    if (parameters.empty()) {
        writer.write(itanium::Terminal::RqRequiresExpression);
    } else {
        writer.write(itanium::Terminal::RQRequiresParameters);
        for (Parameter parameter : parameters)
            type(parameter.type.unqualified());
        writer.write(itanium::Terminal::Underscore);
    }
    /* [impl.clang]: only one with parameters is a prototype scope */
    if (!parameters.empty())
        requirements.append(e);
    for (Expression requirement : e.operands()) {
        if (requirement.requirement_kind() == RequirementKind::Type) {
            writer.write(itanium::Terminal::TTypeRequirement);
            type(requirement.requirement_type());
            continue;
        }
        if (requirement.requirement_kind() == RequirementKind::Nested) {
            writer.write(itanium::Terminal::QRequiresClause);
            expression(requirement.requirement_expression());
            continue;
        }
        writer.write(itanium::Terminal::XRequirement);
        expression(requirement.requirement_expression());
        if (requirement.requirement_noexcept())
            writer.write(itanium::Terminal::NNoexceptRequirement);
        if (auto constraint = requirement.requirement_constraint()) {
            writer.write(itanium::Terminal::RReturnTypeRequirement);
            concept_name(*constraint);
        }
    }
    if (!parameters.empty())
        requirements.truncate(requirements.size() - 1);
    writer.write(itanium::Terminal::EEnd);
}

/* "<expression> ::= sz <expression>  # sizeof (expression)", st <type>
   of a type-id, az and at alignof's; [impl.clang]: one that depends on
   nothing is its value, a <expr-primary> */
void Mangler::measured(Expression e)
{
    if (!e.is_value_dependent() && !e.counts_pack()) {
        expr_primary(e.type(), e.value());
        return;
    }
    auto operand = e.measured_operand();
    /* "::= sZ <template-param>  # sizeof...(T), size of a template
       parameter pack", "::= sZ <function-param>" */
    if (e.counts_pack()) {
        writer.write(itanium::Terminal::SZSizeofPack);
        /* (the <template-param> itself, no substitution candidate) */
        if (operand)
            expression(*operand);
        else if (auto position = e.measured_type().as_template_parameter())
            write_parameter(*position);
        else
            type(e.measured_type());
        return;
    }
    /* [impl.clang]: __alignof__ a vendor extended expression,
       u11__alignof__ and its operand (a type, or X <expression> E), E */
    if (e.spelled_vendor_alignof()) {
        writer.write(itanium::Terminal::UVendorType);
        writer.source_name("__alignof__");
        if (operand) {
            writer.write(itanium::Terminal::XTemplateArgExpression);
            expression(*operand);
            writer.write(itanium::Terminal::EEnd);
        } else {
            type(e.measured_type());
        }
        writer.write(itanium::Terminal::EEnd);
        return;
    }
    if (operand) {
        if (e.measures_alignment())
            writer.write(itanium::Terminal::AzAlignofExpression);
        else
            writer.write(itanium::Terminal::SzSizeofExpression);
        expression(*operand);
        return;
    }
    if (e.measures_alignment())
        writer.write(itanium::Terminal::AtAlignofType);
    else
        writer.write(itanium::Terminal::StSizeofType);
    type(e.measured_type());
}

void Mangler::expression(Expression e)
{
    switch (e.kind()) {
    case ExpressionKind::Literal:
        literal(e);
        return;
    case ExpressionKind::StringLiteral:
        writer.write(itanium::Terminal::LExprPrimary);
        type(e.type());
        writer.write(itanium::Terminal::EEnd);
        return;
    case ExpressionKind::Enumerator:
        expr_primary(e.type(), e.value());
        return;
    case ExpressionKind::TemplateParameterValue:
        write_parameter(e.template_parameter());
        return;
    case ExpressionKind::Name:
        entity_reference(e.named());
        return;
    case ExpressionKind::This:
        writer.write(itanium::Terminal::FpTThisParameter);
        return;
    /* (implicit: not written) */
    case ExpressionKind::LvalueToRvalue:
    case ExpressionKind::Materialize:
        expression(e.operand());
        return;
    case ExpressionKind::Conversion:
        if (e.is_explicit())
            written_cast(e.written_cast(), e.type());
        expression(e.operand());
        return;
    case ExpressionKind::AddressOf:
        writer.write(itanium::OperatorName::AdAddressOf);
        expression(e.operand());
        return;
    case ExpressionKind::MemberAddress:
        writer.write(itanium::OperatorName::AdAddressOf);
        entity_reference(e.named());
        return;
    case ExpressionKind::Indirection:
        writer.write(itanium::OperatorName::DeDereference);
        expression(e.operand());
        return;
    case ExpressionKind::Binary:
        writer.write(operator_of(e.binary_operator()));
        operands(e);
        return;
    case ExpressionKind::Unary:
        /* [ext:gnu_complex], [impl.clang]: __real__ and __imag__ are not
           mangled */
        if (!names_part(e.unary_operator()))
            writer.write(operator_of(e.unary_operator()));
        operands(e);
        return;
    case ExpressionKind::Logical:
        /* (the conjunct no one wrote) */
        if (e.left().is_implied_requirement()) {
            expression(e.right());
            return;
        }
        writer.write(logical_of(e.is_logical_and()));
        operands(e);
        return;
    case ExpressionKind::Comma:
        writer.write(itanium::OperatorName::CmComma);
        operands(e);
        return;
    case ExpressionKind::Conditional:
        writer.write(itanium::OperatorName::QuConditional);
        operands(e);
        return;
    case ExpressionKind::Noexcept:
        writer.write(itanium::Terminal::NxNoexcept);
        expression(e.operand());
        return;
    case ExpressionKind::SizeOf:
        measured(e);
        return;
    /* "<expression> ::= u <source-name> <template-arg>* E  # vendor
       extended expression" */
    case ExpressionKind::TypeTrait:
        writer.write(itanium::Terminal::UVendorType);
        writer.source_name(type_trait_keyword(e.trait()));
        for (Type argument : e.trait_arguments())
            type(argument);
        writer.write(itanium::Terminal::EEnd);
        return;
    case ExpressionKind::Member:
        member_access(e.object(), e.accessed_member().name(),
                      e.through_arrow());
        return;
    case ExpressionKind::DependentMember:
        dependent_member_access(e);
        return;
    case ExpressionKind::Call:
        writer.write(itanium::OperatorName::ClCall);
        entity_reference(e.called());
        operands(e);
        writer.write(itanium::Terminal::EEnd);
        return;
    case ExpressionKind::IndirectCall:
        writer.write(itanium::OperatorName::ClCall);
        operands(e);
        writer.write(itanium::Terminal::EEnd);
        return;
    case ExpressionKind::MemberCall: {
        writer.write(itanium::OperatorName::ClCall);
        /* (the object's address: E1 of E1.f, the pointer of E1->f) */
        Expression pointer = e.object_pointer();
        bool arrow = true;
        if (pointer.kind() == ExpressionKind::AddressOf) {
            pointer = pointer.operand();
            arrow = pointer.kind() == ExpressionKind::Indirection &&
                    pointer.parentheses() == 0;
        }
        member_access(pointer, e.called().name(), arrow);
        for (Expression argument : e.arguments())
            expression(argument);
        writer.write(itanium::Terminal::EEnd);
        return;
    }
    case ExpressionKind::UnresolvedName: {
        Scope region = e.unresolved_scope();
        written_scope(region, e.written_qualifier());
        base_unresolved_name(e.unresolved_name());
        if (auto specified = e.type().as_dependent_specialization())
            written_args(context.specialization(*specified));
        else if (auto arguments = e.type().dependent_name_arguments())
            written_args(*arguments);
        return;
    }
    case ExpressionKind::DependentScopeName:
        unresolved_scope(e.scoped_qualifier(), e.written_qualifier());
        dependent_base_name(e.dependent_named());
        return;
    case ExpressionKind::VariableTemplateId: {
        Specialization written = context.specialization(e.written_variable());
        written_scope(written.of().scope(), e.written_qualifier());
        source_name(written.of().name());
        written_args(written);
        return;
    }
    case ExpressionKind::Requires:
        requires_expression(e);
        return;
    /* "<expression> ::= il <braced-expression>* E" */
    case ExpressionKind::BracedList:
        writer.write(itanium::Terminal::IlBracedList);
        operands(e);
        writer.write(itanium::Terminal::EEnd);
        return;
    /* "<expression> ::= tl <type> <braced-expression>* E" (a constructor's
       default arguments too, [impl.clang]) */
    case ExpressionKind::Construct:
    case ExpressionKind::Aggregate: {
        if (e.type().as_complex()) {
            context.not_yet(e.where(), "abi:mangle.expr-primary",
                            "mangling a complex constant");
            return;
        }
        writer.write(itanium::Terminal::TlBracedCast);
        type(e.type());
        uint32_t count = e.argument_count();
        if (e.kind() == ExpressionKind::Aggregate)
            count = *e.written_clauses();
        for (uint32_t i = 0; i < count; i++)
            expression(e.argument(i));
        writer.write(itanium::Terminal::EEnd);
        return;
    }
    case ExpressionKind::Dependent:
        dependent(e);
        return;
    default:
        VBUG("an expression the analysis lets into a signature has no "
             "production");
    }
}

/*
 * [abi:mangle.decltype]:
 *
 *     <decltype> ::= Dt <expression> E  # decltype of an id-expression or class member access (C++11)
 *                ::= DT <expression> E  # decltype of an expression (C++11)
 */
void Mangler::decltype_type(Expression operand)
{
    bool entity = operand.kind() == ExpressionKind::Name ||
                  operand.kind() == ExpressionKind::Member ||
                  operand.kind() == ExpressionKind::DependentMember ||
                  operand.kind() == ExpressionKind::DependentScopeName ||
                  operand.kind() == ExpressionKind::UnresolvedName ||
                  operand.kind() == ExpressionKind::TemplateParameterValue;
    if (entity && operand.parentheses() == 0)
        writer.write(itanium::Terminal::DtDecltypeEntity);
    else
        writer.write(itanium::Terminal::DTDecltypeExpression);
    expression(operand);
    writer.write(itanium::Terminal::EEnd);
}

} // namespace cplusplus::sema2
