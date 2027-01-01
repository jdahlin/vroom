/*
 * function.cpp: what the analysis establishes of a declared function
 * (model/function.h's mutations): its specifiers' effects, its role in
 * its class, its definition, written in the context's storage, with the
 * class's records that depend on them kept in step.  Whether a function
 * may be any of these is the clause rules' to decide.
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>

module cplusplus;

import :internal;
import :context;

extern "C++" {

namespace cplusplus::sema
{

/* (the function's record, to change in place: the owner checked by the
   context; acquired again after anything that may grow a table) */
auto &Function::mutable_record(Context &context)
{
    return context.get_record(*this);
}

auto &Function::mutable_rare(Context &context)
{
    return context.rare_record(*this);
}

/* what `merged` has and `before` had not is nothing to who only names the
   class, whose definition brings it: an alignment and a layout are a complete
   class's; and [impl.clang] the default visibility is what the symbols made
   of the class have anyway, when nothing gives them another */
static bool is_of_definition_alone(const Context &context, Declaration defined,
                                   const SymbolAttributes &before,
                                   const SymbolAttributes &merged)
{
    const SymbolAttributes a = before.without_alignment();
    const SymbolAttributes b = merged.without_alignment();
    if (a == b)
        return true;
    if (context.hides_symbols ||
        a.without_visibility() != b.without_visibility())
        return false;
    for (SymbolVisibility said :
         std::to_array({a.visibility, b.visibility, a.type_visibility,
                        b.type_visibility}))
        if (said != SymbolVisibility::Unsaid &&
            said != SymbolVisibility::Default)
            return false;
    for (auto around = defined.scope().owner(); around;
         around = around->scope().owner()) {
        const SymbolAttributes &asked = around->symbol_attributes();
        if (asked.visibility != SymbolVisibility::Unsaid ||
            asked.type_visibility != SymbolVisibility::Unsaid)
            return false;
    }
    return true;
}

void Declaration::add_symbol_attributes(Context &context,
                                        const SymbolAttributes &added,
                                        bool defines_class) const
{
    if (added.asks_nothing() && !added.no_debug.asked && !added.locks.count &&
        !added.advice.any())
        return;
    const SymbolAttributes before = symbol_attributes();
    SymbolAttributes merged = before;
    merged.merge(added);
    /* (a library's namespaces say the same each time they are reopened) */
    if (merged != before &&
        !(defines_class && context.watch() &&
          is_of_definition_alone(context, *this, before, merged)))
        context.altered(*this);
    context.set_symbol_attributes(*this, merged);
    if (added.asks(SymbolRequest::InternalLinkage) &&
        (as_function() || as_variable()))
        mark_internal(context);
}

void Declaration::add_advice(Context &context, const UseAdvice &added) const
{
    SymbolAttributes asked;
    asked.advice = added;
    add_symbol_attributes(context, asked);
}

void Declaration::add_pragma_visibility(Context &context, Location at) const
{
    SymbolAttributes asked;
    asked.visibility = context.pragma_visibility(at);
    if (asked.visibility == SymbolVisibility::Unsaid ||
        symbol_attributes().visibility != SymbolVisibility::Unsaid)
        return;
    auto pattern_of = as_template();
    bool type =
        as_class() || as_enumeration() ||
        (pattern_of && pattern_of->templated() == DeclarationKind::Class);
    if (!type) {
        auto around = scope().owner();
        if (around && around->as_class())
            return;
        auto variable = as_variable();
        bool here = variable && variable->definition_where() == at;
        if (is_defined() && !here && !pattern_of)
            return;
    }
    add_symbol_attributes(context, asked);
}

void Declaration::mark_without_linkage(Context &context) const
{
    context.storage.declarations[slot].without_linkage = true;
}

void Context::used_undefined(Declaration entity, Location at)
{
    Storage::DeclarationRecord &record = get_declaration(entity);
    if (record.used_undefined)
        return;
    record.used_undefined = true;
    undefined_uses.append({.entity = entity.index(), .at = at});
}

void Declaration::mark_internal(Context &context) const
{
    if (!context.storage.declarations[slot].internal)
        context.altered(*this);
    context.storage.declarations[slot].internal = true;
}

void Function::mark_inline(Context &context)
{
    auto &record = mutable_record(context);
    if (!record.inline_)
        context.altered(*this);
    record.inline_ = true;
}

void Function::mark_defined_in_class(Context &context, bool written)
{
    /* (a local class's: emitted where the function around it is, which may
       be inline and another unit's.  clang's is emitted by the unit of the
       module, used or not) */
    bool local = false;
    for (Optional<Scope> in = scope(); in; in = in->enclosing())
        local = local || in->is_block();
    if (written || local || !context.attaches_to_module())
        mark_inline(context);
}

void Function::mark_declared_outside(Context &context)
{
    mutable_record(context).declared_outside = true;
}

void Function::mark_inline_out_of_class(Context &context)
{
    auto &record = mutable_record(context);
    if (record.inline_)
        return;
    record.inline_ = true;
    record.inline_out_of_class = true;
}

void Function::mark_library_builtin(Context &context, BuiltinId id)
{
    mutable_rare(context).library_builtin = id;
}

void Function::mark_header_instruction(Context &context, X86Operation operation)
{
    mutable_rare(context).header_instruction = operation;
}

void Function::mark_replaceable(Context &context, ReplaceableAllocation form)
{
    mutable_rare(context).replaceable_allocation = form;
}

void Function::declare_inline(Context &context, bool inline_)
{
    auto &record = mutable_record(context);
    record.inline_ = inline_;
}

void Function::declare_constexpr(Context &context, ConstexprKind kind)
{
    mutable_record(context).constexpr_kind = kind;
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
    mutable_rare(context).explicit_condition = condition.index();
}

void Function::constrain(Context &context, Expression trailing)
{
    mutable_rare(context).trailing_requires_clause = trailing.index();
}

void Function::set_satisfied(Context &context, Satisfaction satisfied)
{
    mutable_rare(context).satisfied = satisfied;
}

void Function::mark_refused(Context &context)
{
    mutable_record(context).refused = true;
}

void Function::mark_ineligible(Context &context)
{
    mutable_record(context).ineligible = true;
}

void Function::mark_noreturn(Context &context)
{
    auto &record = mutable_record(context);
    record.noreturn_ = true;
}

void Function::mark_coroutine(Context &context)
{
    auto &record = mutable_record(context);
    record.coroutine = true;
    record.constexpr_kind = ConstexprKind::None;
}

void Function::mark_not_constexpr(Context &context)
{
    mutable_record(context).constexpr_kind = ConstexprKind::None;
}

void Function::mark_nonnull(Context &context, uint64_t indices)
{
    auto &record = mutable_record(context);
    uint32_t before = is_called_on_object() && !has_explicit_object();
    auto how = NullArgument::Named;
    if (indices == every_pointer)
        how = NullArgument::Every;
    uint32_t i = 0;
    for (Parameter parameter : parameters()) {
        uint32_t position = i++;
        Type type = parameter.type.without_reference();
        if (position + before >= 64 ||
            !((indices >> (position + before)) & 1) ||
            (!type.as_pointer() && !type.is_dependent()))
            continue;
        context.refuse_null_argument(record.parameters, position, how);
        record.parameters.null_arguments = true;
    }
}

void Function::mark_null_argument(Context &context, uint32_t i,
                                  NullArgument how)
{
    auto &record = mutable_record(context);
    context.refuse_null_argument(record.parameters, i, how);
    record.parameters.null_arguments = true;
}

void Function::mark_alignment(Context &context, uint64_t indices)
{
    auto &record = mutable_record(context);
    uint32_t position = is_called_on_object() && !has_explicit_object();
    for (uint32_t i = 0; i < parameters().size(); i++, position++) {
        if (position >= 64 || !((indices >> position) & 1))
            continue;
        context.mark_alignment_parameter(record.parameters, i);
        record.parameters.null_arguments = true;
    }
}

void Function::mark_static_member(Context &context)
{
    auto &record = mutable_record(context);
    record.static_member = true;
}

void Function::mark_virtual(Context &context, Class of, bool final_, bool pure)
{
    context.get_record(of).polymorphic = true;
    auto &record = mutable_record(context);
    record.virtual_ = true;
    record.final_ = final_;
    record.pure = pure;
}

void Function::assign_vtable_slot(Context &context, uint32_t given)
{
    mutable_rare(context).vtable_slot = given;
}

void Function::await_body(Context &context, Statement placeholder)
{
    context.get_declaration(*this).defined = true;
    mutable_record(context).body = placeholder.index();
}

void Function::body_not_analysed(Context &context)
{
    mutable_record(context).body = {};
}

void Function::define(Context &context, Statement body,
                      FunctionParameters parameters, Scope parameter_scope)
{
    context.get_declaration(*this).defined = true;
    auto &record = mutable_record(context);
    record.body = body.index();
    /* (a constant expression in a type may call it now; an instance is
       defined where it is called) */
    if (!Declaration(*this).instantiated_from())
        context.substituted_types.found_otherwise();
    context.gains_definition(*this, body.where());
    record.definition_parameters = parameters;
    record.parameter_scope = parameter_scope.index();
    /* (its class's virtual tables are used by a constructor or destructor,
       or emitted with its key function; not by a template's pattern: what
       it defines uses them when it is instantiated, [temp.inst]/5) */
    bool structor = is_constructor() || name().is_destructor();
    auto of = object_class();
    /* (but a constructor destroys no object of its class,
       [class.base.init]/12 its subobjects alone) */
    if (of && !is_pattern() &&
        (structor || (is_virtual() && of->key_function() == *this))) {
        ObjectUse use = ObjectUse::Made;
        /* (a virtual table has its virtual destructor, implicit or not) */
        if (name().is_destructor() ||
            (!structor && of->virtual_destructor_slot()))
            use = ObjectUse::MadeAndDestroyed;
        context.mark_constructed(*of, where(), use);
    }
    /* (those of a class that was marked while this was only declared;
       [class.base.init]/6: a delegating constructor's target makes them) */
    if (of && !is_pattern() && name().is_destructor())
        context.mark_subobjects(*of, ObjectUse::Destroyed);
    else if (of && !is_pattern() && structor && !member_initializer(*of))
        context.mark_subobjects(*of, ObjectUse::MadeAndDestroyed);
}

void Function::deduce_return_type(Context &context, Type deduced)
{
    auto &record = mutable_record(context);
    if (!rare().declared_return)
        mutable_rare(context).declared_return = record.return_type;
    record.return_type = deduced.stored();
}

void Function::know_return_type(Context &context, Type written)
{
    deduce_return_type(context, written);
    mutable_record(context).return_known = true;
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
    /* ([dcl.fct.def.default]/3: implicitly, on its first declaration) */
    if (constexpr_ && record.constexpr_kind == ConstexprKind::None &&
        record.inline_)
        record.constexpr_kind = ConstexprKind::Constexpr;
    if (!record.parameters.noexcept_written && !record.defaulted_later)
        record.parameters.non_throwing = non_throwing;
}

const char *Context::deleted_text(Function f) const
{
    auto message = f.deleted_message();
    if (!message)
        return "";
    size_t length = 0;
    return spelling(*message, &length);
}

void Function::mark_deleted(Context &context, Optional<Name> message)
{
    context.get_declaration(*this).defined = true;
    auto &record = mutable_record(context);
    record.deleted = true;
    if (message)
        mutable_rare(context).deleted_message = message;
    /* [dcl.fct.def.default]/5: a function deleted on its first declaration
       is not user-provided; [class.default.ctor]/3, [class.dtor]/8: trivial
       then, but for what its subobjects' and virtual functions say */
    if (auto of = object_class()) {
        auto &owner = context.get_record(*of);
        if (name().is_destructor())
            owner.nontrivial_destructor = is_virtual();
        if (is_constructor() && parameters().empty() &&
            !parameters().variadic() && !is_ineligible())
            owner.nontrivial_default_constructor = owner.member_initialized;
    }
    /* [dcl.fct.def.delete]/4: "A deleted function is implicitly an inline
       function" */
    mark_inline(context);
}

void Function::mark_virtual_written(Context &context, bool virtual_,
                                    bool override_)
{
    auto &record = mutable_record(context);
    record.virtual_written = virtual_;
    record.override_written = override_;
}

void Function::mark_comparison_reported(Context &context)
{
    mutable_record(context).comparison_reported = true;
}

void Function::mark_ill_formed_comparison(Context &context, bool ill_formed)
{
    mutable_record(context).ill_formed_comparison = ill_formed;
}

void Function::mark_diagnosed_body(Context &context)
{
    mutable_record(context).diagnosed_body = true;
}

void Function::body_failed(Context &context)
{
    mutable_record(context).body_failed = true;
}

void Function::mark_failed_coroutine(Context &context)
{
    mutable_record(context).failed_coroutine = true;
}

void Function::mark_defaulted_later(Context &context)
{
    mutable_record(context).defaulted_later = true;
}

void Function::mark_constructor_template_of(Context &context, Class of)
{
    mutable_record(context).constructor = true;
    auto &owner = context.get_record(of);
    owner.constructors++;
    /* [class.default.ctor]/1: a specialization of it may be a default
       constructor, a user-provided one */
    if (parameters().required() == 0)
        owner.nontrivial_default_constructor = true;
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
    mutable_rare(context).friend_of_instance = made.index();
}

void Function::mark_friend_constraint_enclosing(Context &context)
{
    mutable_record(context).friend_names_enclosing = true;
}

void Function::mark_constructor_of(Context &context, Class of, bool eligible)
{
    /* [class.default.ctor]/1: "If there is no user-declared constructor for
       class X, a non-explicit constructor having no parameters is
       implicitly declared as defaulted"; a declared one is not trivial
       (/3: "not user-provided"; mark_defaulted_in's is) */
    bool default_ = parameters().required() == 0;
    mutable_record(context).constructor = true;
    auto &owner = context.get_record(of);
    owner.constructors++;
    if (default_ && eligible) {
        owner.several_default_constructors =
            static_cast<bool>(owner.default_constructor);
        owner.default_constructor = index();
        owner.nontrivial_default_constructor = true;
    }
}

void Function::mark_copying_constructor(Context &context, Class of,
                                        bool eligible)
{
    check_element(stored_in(context.storage));
    auto &owner = context.get_record(of);
    owner.copy_constructor_declared = true;
    owner.nontrivial_copy = owner.nontrivial_copy || eligible;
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
    /* [dcl.fct.def.default]/3: "A function explicitly defaulted on its
       first declaration is implicitly inline" */
    mark_inline(context);
    /* [class.dtor]/8: trivial "if it is not user-provided and if: the
       destructor is not virtual" and its subobjects' are */
    if (name().is_destructor()) {
        context.get_record(of).nontrivial_destructor = is_virtual();
        return;
    }
    if (!is_constructor())
        return;
    /* [class.default.ctor]/3.3: a default member initializer before it keeps
       it from being trivial (a nested class's initializer is analysed later
       than the classes that have such a member are complete) */
    auto &owner = context.get_record(of);
    if (parameters().empty() && !is_ineligible())
        owner.nontrivial_default_constructor = owner.member_initialized;
}

void Function::mark_implicit(Context &context, bool constructor)
{
    context.get_declaration(*this).defined = true;
    auto &record = mutable_record(context);
    record.implicit_ = true;
    record.defaulted = true;
    record.constructor = constructor;
    mark_inline(context);
}

void Function::mark_inherited(Context &context, Class of, Function constructor)
{
    if (constructor.is_deleted())
        mark_deleted(context);
    context.get_declaration(*this).defined = true;
    auto &record = mutable_record(context);
    mutable_rare(context).inherited_from = constructor.index();
    record.constructor = true;
    record.explicit_ = constructor.is_explicit();
    mark_inline(context);
    auto &owner = context.get_record(of);
    /* (a class with constructors of its own, and so no implicit default
       one: the base's) */
    if (parameters().required() == 0 && owner.constructors != 0 &&
        !owner.default_constructor) {
        owner.default_constructor = index();
        owner.nontrivial_default_constructor = true;
    }
}

void Function::refuse_deduction(Context &context)
{
    mutable_record(context).refused = true;
}

void Function::settle_defaulted(Context &context, const Defaulted &found)
{
    auto &record = mutable_record(context);
    record.deleted = found.defined_deleted;
    record.trivial = found.trivial;
    record.ignored = found.ignored;
    record.refused = found.refused;
    record.atomic_copy = found.atomic_copy;
    /* [except.spec]/11: without a noexcept-specifier, as the functions the
       implicit one calls */
    if (!record.parameters.noexcept_written) {
        record.parameters.non_throwing = !found.throwing;
        record.definition_parameters.non_throwing = !found.throwing;
    }
    /* [dcl.fct.def.default]/3: "implicitly considered to be constexpr if
       the implicit declaration would be" */
    if (found.constexpr_ && record.constexpr_kind == ConstexprKind::None)
        record.constexpr_kind = ConstexprKind::Constexpr;
}

/* (the lists are appended first: the record is acquired after) */
void Function::set_member_initializers(
    Context &context, CheckedSpan<const Declaration> initialized,
    CheckedSpan<const Expression> initializers)
{
    /* (the two lists in step: Function::member_initializer) */
    check_element(initialized.size() == initializers.size());
    /* (none, and none before: nothing to record) */
    if (initialized.empty() && rare().initialized.count == 0)
        return;
    auto variables = list(context.storage.variable_lists, initialized);
    auto expressions = list(context.storage.expression_lists, initializers);
    mutable_rare(context).initialized = variables;
    mutable_rare(context).initializers = expressions;
}

} // namespace cplusplus::sema

} // extern "C++"
