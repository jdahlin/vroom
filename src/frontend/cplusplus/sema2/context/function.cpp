/*
 * function.cpp: what the analysis establishes of a declared function
 * (model/function.h's mutations): its specifiers' effects, its role in
 * its class, its definition, written in the context's storage, with the
 * class's records that depend on them kept in step.  Whether a function
 * may be any of these is the clause rules' to decide.
 */
#include "context.h"
#include "lists.h"

#include <algorithm>

namespace cplusplus::sema2
{

/* (the function's record, to change in place: the owner checked by the
   context; acquired again after anything that may grow a table) */
auto &Function::mutable_record(Context &context)
{
    return context.get_record(*this);
}

void Declaration::add_symbol_attributes(Context &context,
                                        const SymbolAttributes &added) const
{
    if (added == SymbolAttributes())
        return;
    SymbolAttributes merged = symbol_attributes();
    merged.merge(added);
    context.set_symbol_attributes(*this, merged);
}

void Function::mark_inline(Context &context)
{
    auto &record = mutable_record(context);
    record.inline_ = true;
}

void Function::declare_inline(Context &context, bool inline_)
{
    auto &record = mutable_record(context);
    record.inline_ = inline_;
}

void Function::mark_immediate(Context &context)
{
    auto &record = mutable_record(context);
    record.constexpr_kind = ConstexprKind::Consteval;
}

void Function::mark_explicit(Context &context)
{
    auto &record = mutable_record(context);
    record.explicit_ = true;
}

void Function::explicit_if(Context &context, Expression condition)
{
    auto &record = mutable_record(context);
    record.explicit_condition = condition.index();
}

void Function::mark_noreturn(Context &context)
{
    auto &record = mutable_record(context);
    record.noreturn_ = true;
}

void Function::mark_nonnull(Context &context)
{
    auto &record = mutable_record(context);
    record.nonnull_ = true;
}

void Function::mark_static_member(Context &context)
{
    auto &record = mutable_record(context);
    record.static_member = true;
}

/* (the function's slot and its class's count of slots together: the
   count is where the next slot goes) */
void Function::mark_virtual(Context &context, Class of,
                            Optional<uint32_t> given_slot, bool final_)
{
    uint32_t inherited = 0;
    if (auto primary = of.primary_base())
        inherited = primary->vtable_functions();
    bool destructor = name().is_destructor();
    auto &owner = context.get_record(of);
    owner.polymorphic = true;
    owner.vtable_functions = std::max(owner.vtable_functions, inherited);
    auto &record = mutable_record(context);
    record.virtual_ = true;
    record.final_ = final_;
    if (given_slot) {
        record.vtable_slot = *given_slot;
        return;
    }
    /* (a destructor's two: complete and deleting, [abi:vtable-components]) */
    record.vtable_slot = owner.vtable_functions;
    owner.vtable_functions++;
    if (destructor)
        owner.vtable_functions++;
}

void Function::define(Context &context, Statement body,
                      FunctionParameters parameters, Scope parameter_scope)
{
    context.get_declaration(*this).defined = true;
    auto &record = mutable_record(context);
    record.body = body.index();
    record.definition_parameters = parameters;
    record.parameter_scope = parameter_scope.index();
}

void Function::deduce_return_type(Context &context, Type deduced)
{
    auto &record = mutable_record(context);
    if (!record.declared_return)
        record.declared_return = record.return_type;
    record.return_type = deduced.stored();
}

void Function::mark_defaulted_comparison(Context &context, bool first)
{
    context.get_declaration(*this).defined = true;
    auto &record = mutable_record(context);
    record.defaulted = true;
    record.inline_ = record.inline_ || first;
}

void Function::define_comparison(Context &context, bool constexpr_,
                                 bool non_throwing)
{
    auto &record = mutable_record(context);
    if (!constexpr_)
        record.constexpr_kind = ConstexprKind::None;
    /* ([dcl.fct.def.default]/3: implicitly, on its first declaration) */
    else if (record.constexpr_kind == ConstexprKind::None && record.inline_)
        record.constexpr_kind = ConstexprKind::Constexpr;
    if (!record.parameters.noexcept_written)
        record.parameters.non_throwing = non_throwing;
}

void Function::mark_deleted(Context &context)
{
    context.get_declaration(*this).defined = true;
    auto &record = mutable_record(context);
    record.deleted = true;
}

void Function::mark_constructor_template_of(Context &context, Class of)
{
    mutable_record(context).constructor = true;
    context.get_record(of).constructors++;
}

void Function::mark_constructor_specialization(Context &context)
{
    mutable_record(context).constructor = true;
}

void Function::mark_befriended_pattern(Context &context)
{
    mutable_record(context).befriended_pattern = true;
}

void Function::mark_friend_of_instance(Context &context, Class made)
{
    mutable_record(context).friend_of_instance = made.index();
}

void Function::mark_constructor_of(Context &context, Class of)
{
    /* [class.default.ctor]/1: "If there is no user-declared constructor for
       class X, a non-explicit constructor having no parameters is
       implicitly declared as defaulted"; a declared one is not trivial
       (/3: "not user-provided"; mark_defaulted_in's is) */
    ParameterList declared = parameters();
    bool default_ = declared.required() == 0 && !declared.variadic();
    /* [class.copy.ctor]/1, /2: "A non-template constructor for class X is
       a copy constructor if its first parameter is of type X&, const X&,
       volatile X& or const volatile X&, and either there are no other
       parameters or else all other parameters have default arguments";
       /2, a move constructor's, is X&& (default arguments are not
       analysed yet: one parameter) */
    Optional<ReferenceType> reference;
    if (declared.size() == 1 && !declared.variadic())
        reference = (*declared.begin()).type.as_reference();
    /* (as_class first: an array's cv-unqualified type is another record,
       which unqualified() does not make) */
    Optional<Class> referred;
    if (reference)
        referred = reference->referred().as_class();
    bool copy = referred && *referred == of;
    mutable_record(context).constructor = true;
    auto &owner = context.get_record(of);
    owner.constructors++;
    if (default_) {
        owner.default_constructor = index();
        owner.nontrivial_default_constructor = true;
    }
    if (!copy)
        return;
    owner.copy_constructor_declared = true;
    owner.nontrivial_copy = true;
    if (reference->is_lvalue())
        owner.lvalue_copy_constructor = true;
    else
        owner.move_constructor = index();
}

void Function::mark_destructor_of(Context &context, Class of)
{
    check_element(stored_in(context.storage));
    auto &owner = context.get_record(of);
    owner.destructor = index();
    owner.nontrivial_destructor = true;
}

void Function::mark_defaulted_in(Context &context, Class of)
{
    context.get_declaration(*this).defined = true;
    mutable_record(context).defaulted = true;
    /* [class.dtor]/8: trivial "if it is not user-provided and if: the
       destructor is not virtual" and its subobjects' are */
    if (name().is_destructor()) {
        context.get_record(of).nontrivial_destructor = is_virtual();
        return;
    }
    if (!is_constructor())
        return;
    if (parameters().empty()) {
        context.get_record(of).nontrivial_default_constructor = false;
        return;
    }
    /* [class.copy.ctor]/11: a copy or move constructor is trivial "if it
       is not user-provided" (and its subobjects' are, decided at the
       class's closing brace): not trivial while another is user-provided */
    bool provided = false;
    for (Declaration member : of.members()) {
        auto other = member.as_function();
        if (!other || !other->is_constructor() || other->is_defaulted())
            continue;
        ParameterList parameters = other->parameters();
        if (parameters.size() != 1 || parameters.variadic())
            continue;
        auto reference = (*parameters.begin()).type.as_reference();
        provided = provided ||
                   (reference &&
                    reference->referred().unqualified() == Type::of_class(of));
    }
    context.get_record(of).nontrivial_copy = provided;
}

/* (the lists are appended first: the record is acquired after) */
void Function::set_member_initializers(
    Context &context, CheckedSpan<const Declaration> initialized,
    CheckedSpan<const Expression> initializers)
{
    /* (the two lists in step: Function::member_initializer) */
    check_element(initialized.size() == initializers.size());
    auto variables = list(context.storage.variable_lists, initialized);
    auto expressions = list(context.storage.expression_lists, initializers);
    auto &record = mutable_record(context);
    record.initialized = variables;
    record.initializers = expressions;
}

} // namespace cplusplus::sema2
