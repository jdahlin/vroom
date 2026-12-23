/*
 * mangling-operations.cpp: [abi:expressions]: the operations of a signature
 * that are more than an operator and its operands: an operator function's
 * call, new, delete, a destructor's call, and the calls of a name that
 * qualified lookup found one function of.
 */
#include "mangling.h"
#include <string_view>

namespace cplusplus::sema2
{

/* the first operand of an operator's call: a member's object, the operand
   the pointer to it was taken of, else the first argument */
static Expression first_operand(Expression call)
{
    if (call.kind() != ExpressionKind::MemberCall)
        return call.argument(0);
    Expression pointer = call.object_pointer();
    if (pointer.kind() == ExpressionKind::AddressOf)
        return pointer.operand();
    return pointer;
}

void Mangler::later_arguments(Expression call, uint32_t from)
{
    for (uint32_t i = from; i < call.argument_count(); i++)
        expression(call.argument(i));
}

/* [impl.clang]: a call written with an operator is written as that
   operation: cl of the object of (), ix of [], else the operator-name with
   the operands, a postfix ++ or -- with its int operand */
void Mangler::operator_expression(Expression call)
{
    bool member = call.kind() == ExpressionKind::MemberCall;
    /* (the object first: a member's apart from its arguments) */
    uint32_t first = 0;
    if (!member)
        first = 1;
    Expression object = first_operand(call);
    uint32_t count = 1 + call.argument_count() - first;
    switch (call.called().name().operator_token()) {
    /* (no E after the arguments) */
    case PreprocessingOpOrPunc::LeftParenthesis:
        writer.write(itanium::OperatorName::ClCall);
        expression(object);
        later_arguments(call, first);
        return;
    case PreprocessingOpOrPunc::LeftBracket:
        writer.write(itanium::OperatorName::IxSubscript);
        expression(object);
        later_arguments(call, first);
        return;
    /* (a postfix one's int operand is written too) */
    case PreprocessingOpOrPunc::PlusPlus:
    case PreprocessingOpOrPunc::MinusMinus:
        writer.write(operator_name(call.called().name(), 1));
        expression(object);
        later_arguments(call, first);
        return;
    default:
        writer.write(operator_name(call.called().name(), count));
        expression(object);
        later_arguments(call, first);
        return;
    }
}

/*
 * "<expression> ::= [gs] nw <expression>* _ <type> E  # new (expr-list) type",
 * "::= [gs] nw <expression>* _ <type> <initializer>  # new (expr-list) type
 * (init)", "::= [gs] na ..." of an array, whose bound [impl.clang] does not
 * write; "<initializer> ::= pi <expression>* E  # parenthesized
 * initialization", a braced one an il <braced-expression>* E
 */
void Mangler::new_operation(Expression e)
{
    NewForm form = e.new_form();
    if (form.global)
        writer.write(itanium::Terminal::GsGlobalScope);
    if (form.counted)
        writer.write(itanium::OperatorName::NaNewArray);
    else
        writer.write(itanium::OperatorName::NwNew);
    uint32_t at = e.placement_start();
    for (uint32_t i = 0; i < form.placement; i++)
        expression(e.operand(at + i));
    writer.write(itanium::Terminal::Underscore);
    type(e.type().as_pointer()->pointee());
    if (form.written == NewInitializerForm::Parenthesized)
        writer.write(itanium::Terminal::PiParenthesizedInitializer);
    if (form.written == NewInitializerForm::Braced)
        writer.write(itanium::Terminal::IlBracedList);
    if (form.written != NewInitializerForm::None) {
        for (uint32_t i = at + form.placement; i < e.operand_count(); i++)
            expression(e.operand(i));
    }
    /* (the initializer's E, or the E in its place) */
    writer.write(itanium::Terminal::EEnd);
}

/* "<expression> ::= [gs] dl <expression>  # delete expression", "::= [gs] da
   <expression>  # delete [] expression" */
void Mangler::delete_operation(Expression e)
{
    DeleteForm form = e.delete_form();
    if (form.global)
        writer.write(itanium::Terminal::GsGlobalScope);
    if (form.array)
        writer.write(itanium::OperatorName::DaDeleteArray);
    else
        writer.write(itanium::OperatorName::DlDelete);
    expression(e.operand());
}

/* [impl.clang]: a destructor, or a pseudo-destructor, called by its name:
   cl of the member access (pt of an arrow, sr <type> of a qualified one)
   dn <type> E */
void Mangler::destroy_operation(Expression e)
{
    writer.write(itanium::OperatorName::ClCall);
    Expression object = e.operand();
    bool arrow = false;
    if (object.parentheses() == 0 &&
        ((object.kind() == ExpressionKind::Dependent &&
          object.dependent_form() == DependentForm::Indirection) ||
         object.kind() == ExpressionKind::Indirection)) {
        arrow = true;
        object = object.operand(0);
    }
    if (arrow)
        writer.write(itanium::OperatorName::PtArrow);
    else
        writer.write(itanium::Terminal::DtMemberAccess);
    expression(object);
    if (!e.destroys_virtually()) {
        writer.write(itanium::Terminal::SrUnresolvedScope);
        type(e.destroyed_type());
    }
    writer.write(itanium::Terminal::DnDestructorName);
    type(e.destroyed_type());
    writer.write(itanium::Terminal::EEnd);
}

/* the one function, no template, that qualified lookup of `name` finds in
   `region` as of `before`, a static one of a class */
static Optional<Function> one_function(const Context &context, Scope region,
                                       Name name,
                                       Optional<DeclarationIndex> before)
{
    LookupResult visible = context.lookup_in(region, name);
    if (before)
        visible = visible.declared_before(*before);
    Optional<Function> found;
    for (Declaration d : visible) {
        auto function = d.as_function();
        if (!function || found || function->object_class())
            return none_value;
        found = function;
    }
    return found;
}

/* [impl.clang]: a call of a built-in function names it as an external
   function of C language linkage, L _Z <source-name> E */
bool Mangler::builtin_reference(Expression unresolved)
{
    size_t length = 0;
    const char *spelled =
        context.spelling(unresolved.unresolved_name(), &length);
    if (!std::string_view(spelled, length).starts_with("__builtin_") ||
        !context.lookup_in(context.global_scope(), unresolved.unresolved_name())
             .empty())
        return false;
    writer.write(itanium::Terminal::LExprPrimary);
    writer.write(itanium::Terminal::UnderscoreZMangledName);
    source_name(unresolved.unresolved_name());
    writer.write(itanium::Terminal::EEnd);
    return true;
}

/* [impl.clang]: a qualified name of one function is that function, however
   dependent the arguments */
bool Mangler::single_function_reference(Expression unresolved)
{
    WrittenQualifier written = unresolved.written_qualifier();
    if (written.levels == WrittenQualifier::Unnamed ||
        (written.levels == 0 && !written.global) ||
        unresolved.type().dependent_name_arguments() ||
        unresolved.type().as_dependent_specialization())
        return false;
    auto found = one_function(context, unresolved.unresolved_scope(),
                              unresolved.unresolved_name(),
                              unresolved.unresolved_before());
    if (!found)
        return false;
    entity_reference(*found);
    return true;
}

/* ... and a static member function of a class that depends on nothing */
bool Mangler::single_function_member(Expression scoped)
{
    auto class_ = scoped.scoped_qualifier().as_class();
    if (!class_ || scoped.scoped_qualifier().is_dependent())
        return false;
    Type named = scoped.dependent_named();
    if (named.dependent_name_arguments())
        return false;
    auto found = one_function(context, class_->members(),
                              named.as_dependent_name()->name, none_value);
    if (!found)
        return false;
    entity_reference(*found);
    return true;
}

} // namespace cplusplus::sema2
