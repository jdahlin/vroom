/*
 * function-writer.cpp: a function's properties and definition, set as
 * its declaration and definition are analysed (function-writer.h).
 */
#include "function-writer.h"
#include "lists.h"

#include <algorithm>

namespace cplusplus::sema2
{

void FunctionWriter::mark_inline()
{
    context.storage
        .functions[context.storage.declarations[made.index()]
                       .detail.function_record()]
        .inline_ = true;
}

void FunctionWriter::static_member()
{
    context.storage
        .functions[context.storage.declarations[made.index()]
                       .detail.function_record()]
        .static_member = true;
}

void FunctionWriter::mark_virtual(Class of, Optional<uint32_t> slot,
                                  bool final_)
{
    Storage::ClassRecord &record =
        context.storage.classes[context.storage.declarations[of.index()]
                                    .detail.class_record()];
    Storage::FunctionRecord &f =
        context.storage.functions[context.storage.declarations[made.index()]
                                      .detail.function_record()];
    record.polymorphic = true;
    if (auto primary = of.primary_base())
        record.vtable_functions =
            std::max(record.vtable_functions, primary->vtable_functions());
    f.virtual_ = true;
    f.final_ = final_;
    if (slot) {
        f.vtable_slot = *slot;
        return;
    }
    /* (a destructor's two: complete and deleting, [abi:vtable-components]) */
    f.vtable_slot = record.vtable_functions;
    record.vtable_functions++;
    if (made.name().is_destructor())
        record.vtable_functions++;
}

void FunctionWriter::define(Statement body, FunctionParameters parameters,
                            Scope parameter_scope)
{
    Storage::DeclarationRecord &d = context.storage.declarations[made.index()];
    d.defined = true;
    Storage::FunctionRecord &f =
        context.storage.functions[d.detail.function_record()];
    f.body = body.index();
    f.definition_parameters = parameters;
    f.parameter_scope = parameter_scope.index();
}

void FunctionWriter::deleted()
{
    Storage::DeclarationRecord &d = context.storage.declarations[made.index()];
    d.defined = true;
    context.storage.functions[d.detail.function_record()].deleted = true;
}

void FunctionWriter::constructor_of(Class of)
{
    context.storage
        .functions[context.storage.declarations[made.index()]
                       .detail.function_record()]
        .constructor = true;
    Storage::ClassRecord &record =
        context.storage.classes[context.storage.declarations[of.index()]
                                    .detail.class_record()];
    record.constructors++;
    /* [class.default.ctor]/1: "If there is no user-declared constructor for
       class X, a non-explicit constructor having no parameters is
       implicitly declared as defaulted"; a declared one is not trivial
       (/3: "not user-provided"; make_defaulted's is) */
    ParameterList parameters = made.parameters();
    if (parameters.empty() && !parameters.variadic()) {
        record.default_constructor = made.index();
        record.nontrivial_default_constructor = true;
    }
    /* [class.copy.ctor]/1, /2: "A non-template constructor for class X is
       a copy constructor if its first parameter is of type X&, const X&,
       volatile X& or const volatile X&, and either there are no other
       parameters or else all other parameters have default arguments";
       /2, a move constructor's, is X&& (default arguments are not
       analysed yet: one parameter) */
    if (parameters.size() != 1 || parameters.variadic())
        return;
    auto reference = (*parameters.begin()).type.as_reference();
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
            record.move_constructor = made.index();
    }
}

void FunctionWriter::destructor_of(Class of)
{
    Storage::ClassRecord &record =
        context.storage.classes[context.storage.declarations[of.index()]
                                    .detail.class_record()];
    record.destructor = made.index();
    record.nontrivial_destructor = true;
}

void FunctionWriter::defaulted_in(Class of)
{
    Storage::DeclarationRecord &d = context.storage.declarations[made.index()];
    d.defined = true;
    context.storage.functions[d.detail.function_record()].defaulted = true;
    Storage::ClassRecord &record =
        context.storage.classes[context.storage.declarations[of.index()]
                                    .detail.class_record()];
    /* [class.dtor]/8: trivial "if it is not user-provided and if: the
       destructor is not virtual" and its subobjects' are */
    if (made.name().is_destructor()) {
        record.nontrivial_destructor = made.is_virtual();
        return;
    }
    if (!made.is_constructor())
        return;
    if (made.parameters().empty()) {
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

void FunctionWriter::member_initializers(
    CheckedSpan<const Declaration> initialized,
    CheckedSpan<const Expression> initializers)
{
    Storage::FunctionRecord &record =
        context.storage.functions[context.storage.declarations[made.index()]
                                      .detail.function_record()];
    /* (the two lists in step: Function::member_initializer) */
    check_element(initialized.size() == initializers.size());
    record.initialized = list(context.storage.variable_lists, initialized);
    record.initializers = list(context.storage.expression_lists, initializers);
}

} // namespace cplusplus::sema2
