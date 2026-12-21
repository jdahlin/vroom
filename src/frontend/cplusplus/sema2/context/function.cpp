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

/* (the handle's storage is the context's: a function of another
   translation unit's model is never changed through this one) */
void Function::check_owner(const Context &context) const
{
    check_element(home == &context.storage);
}

void Function::mark_inline(Context &context) const
{
    check_owner(context);
    context.storage
        .functions[context.storage.declarations[index()]
                       .detail.function_record()]
        .inline_ = true;
}

void Function::mark_static_member(Context &context) const
{
    check_owner(context);
    context.storage
        .functions[context.storage.declarations[index()]
                       .detail.function_record()]
        .static_member = true;
}

void Function::mark_virtual(Context &context, Class of,
                            Optional<uint32_t> given_slot, bool final_) const
{
    check_owner(context);
    Storage::ClassRecord &record =
        context.storage.classes[context.storage.declarations[of.index()]
                                    .detail.class_record()];
    Storage::FunctionRecord &f =
        context.storage.functions[context.storage.declarations[index()]
                                      .detail.function_record()];
    record.polymorphic = true;
    if (auto primary = of.primary_base())
        record.vtable_functions =
            std::max(record.vtable_functions, primary->vtable_functions());
    f.virtual_ = true;
    f.final_ = final_;
    if (given_slot) {
        f.vtable_slot = *given_slot;
        return;
    }
    /* (a destructor's two: complete and deleting, [abi:vtable-components]) */
    f.vtable_slot = record.vtable_functions;
    record.vtable_functions++;
    if (name().is_destructor())
        record.vtable_functions++;
}

void Function::define(Context &context, Statement body,
                      FunctionParameters parameters,
                      Scope parameter_scope) const
{
    check_owner(context);
    Storage::DeclarationRecord &d = context.storage.declarations[index()];
    d.defined = true;
    Storage::FunctionRecord &f =
        context.storage.functions[d.detail.function_record()];
    f.body = body.index();
    f.definition_parameters = parameters;
    f.parameter_scope = parameter_scope.index();
}

void Function::mark_deleted(Context &context) const
{
    check_owner(context);
    Storage::DeclarationRecord &d = context.storage.declarations[index()];
    d.defined = true;
    context.storage.functions[d.detail.function_record()].deleted = true;
}

void Function::mark_constructor_of(Context &context, Class of) const
{
    check_owner(context);
    context.storage
        .functions[context.storage.declarations[index()]
                       .detail.function_record()]
        .constructor = true;
    Storage::ClassRecord &record =
        context.storage.classes[context.storage.declarations[of.index()]
                                    .detail.class_record()];
    record.constructors++;
    /* [class.default.ctor]/1: "If there is no user-declared constructor for
       class X, a non-explicit constructor having no parameters is
       implicitly declared as defaulted"; a declared one is not trivial
       (/3: "not user-provided"; mark_defaulted_in's is) */
    ParameterList declared = parameters();
    if (declared.empty() && !declared.variadic()) {
        record.default_constructor = index();
        record.nontrivial_default_constructor = true;
    }
    /* [class.copy.ctor]/1, /2: "A non-template constructor for class X is
       a copy constructor if its first parameter is of type X&, const X&,
       volatile X& or const volatile X&, and either there are no other
       parameters or else all other parameters have default arguments";
       /2, a move constructor's, is X&& (default arguments are not
       analysed yet: one parameter) */
    if (declared.size() != 1 || declared.variadic())
        return;
    auto reference = (*declared.begin()).type.as_reference();
    /* (as_class first: an array's cv-unqualified type is another record,
       which unqualified() does not make) */
    Optional<Class> referred;
    if (reference)
        referred = reference->referred().as_class();
    if (referred && *referred == of) {
        record.copy_constructor_declared = true;
        record.nontrivial_copy = true;
        if (reference->is_lvalue())
            record.lvalue_copy_constructor = true;
        else
            record.move_constructor = index();
    }
}

void Function::mark_destructor_of(Context &context, Class of) const
{
    check_owner(context);
    Storage::ClassRecord &record =
        context.storage.classes[context.storage.declarations[of.index()]
                                    .detail.class_record()];
    record.destructor = index();
    record.nontrivial_destructor = true;
}

void Function::mark_defaulted_in(Context &context, Class of) const
{
    check_owner(context);
    Storage::DeclarationRecord &d = context.storage.declarations[index()];
    d.defined = true;
    context.storage.functions[d.detail.function_record()].defaulted = true;
    Storage::ClassRecord &record =
        context.storage.classes[context.storage.declarations[of.index()]
                                    .detail.class_record()];
    /* [class.dtor]/8: trivial "if it is not user-provided and if: the
       destructor is not virtual" and its subobjects' are */
    if (name().is_destructor()) {
        record.nontrivial_destructor = is_virtual();
        return;
    }
    if (!is_constructor())
        return;
    if (parameters().empty()) {
        record.nontrivial_default_constructor = false;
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
    record.nontrivial_copy = provided;
}

void Function::set_member_initializers(
    Context &context, CheckedSpan<const Declaration> initialized,
    CheckedSpan<const Expression> initializers) const
{
    check_owner(context);
    Storage::FunctionRecord &record =
        context.storage.functions[context.storage.declarations[index()]
                                      .detail.function_record()];
    /* (the two lists in step: Function::member_initializer) */
    check_element(initialized.size() == initializers.size());
    record.initialized = list(context.storage.variable_lists, initialized);
    record.initializers = list(context.storage.expression_lists, initializers);
}

} // namespace cplusplus::sema2
