/*
 * class.cpp: what a class's layout establishes of the class, its bases
 * and its data members (model/class.h's mutations), written in the
 * context's storage.  Where each goes is ClassLayout's to decide
 * (class-layout.h).
 */
module;

#include <algorithm>
#include <bit>
#include <stdint.h>

module cplusplus;

import :internal;
import :context;

extern "C++" {

namespace cplusplus::sema
{

void Class::mark_lacking(Context &context)
{
    context.get_record(*this).lacks_subobject = true;
}

bool Context::member_was_refused(Class c)
{
    return get_record(c).member_refused;
}

Optional<uint64_t> Context::names_waiting(Class pattern)
{
    const Storage::ScopeRecord &of = storage.scopes[pattern.members().index()];
    if (!of.pending_known)
        return none_value;
    return of.names_pending;
}

void Context::names_wait(Class pattern, uint64_t names)
{
    Storage::ScopeRecord &of = storage.scopes[pattern.members().index()];
    of.names_pending = names;
    of.pending_known = true;
}

void Context::members_wait(Class made, uint64_t names)
{
    storage.scopes[made.members().index()].names_pending = names;
}

uint64_t Context::waiting_members(Class made) const
{
    return storage.scopes[made.members().index()].names_pending;
}

void Context::member_refused(Class c)
{
    get_record(c).member_refused = true;
}

void Context::member_failed(Class c)
{
    get_record(c).member_failed = true;
}

void DataMember::bind_initializer(Context &context,
                                  Optional<DeclarationIndex> constructor,
                                  Expression value) const
{
    check_element(home == &context.storage);
    DeclarationIndex in;
    if (constructor)
        in = *constructor;
    context.storage.bound_initializers.insert_or_assign({index(), in},
                                                        value.index());
}

void Class::bind_base_construction(Context &context, Class base,
                                   Optional<Function> constructor,
                                   Expression call) const
{
    check_element(home == &context.storage);
    DeclarationIndex in = index();
    if (constructor)
        in = constructor->index();
    context.storage.bound_initializers.insert_or_assign({base.index(), in},
                                                        call.index());
}

void DataMember::mark_overlapping(Context &context) const
{
    SymbolAttributes asked;
    asked.no_unique_address = true;
    add_symbol_attributes(context, asked);
    context.mark_overlapping_member(*scope().owner()->as_class());
}

void Context::mark_overlapping_member(Class c)
{
    get_record(c).overlapping_members = true;
}

void Context::mark_member_initialized(Class c)
{
    get_record(c).member_initialized = true;
    /* [class.default.ctor]/3.3 */
    get_record(c).nontrivial_default_constructor = true;
}

bool Context::mark_subobject_calls_settled(Class c)
{
    bool known = get_record(c).subobject_calls_settled;
    get_record(c).subobject_calls_settled = true;
    return !known;
}

bool Context::mark_copies_declared(Class c)
{
    bool known = get_record(c).copies_declared;
    get_record(c).copies_declared = true;
    return !known;
}

void Context::settle_passing_later(Class c)
{
    if (get_record(c).passing_unsettled)
        return;
    get_record(c).passing_unsettled = true;
    unsettled_passing.append(c);
}

void Context::set_class_calls(Class c, ClassCalls calls)
{
    get_record(c).calls = calls;
}

void Context::set_copied(Class c, bool nontrivially, bool nontrivial_assignment)
{
    get_record(c).nontrivially_copied = nontrivially;
    get_record(c).nontrivial_assignment = nontrivial_assignment;
}

void Context::set_plain(Class c, bool plain)
{
    get_record(c).copies = ClassCopies::Other;
    if (plain)
        get_record(c).copies = ClassCopies::Plain;
}

void Context::mark_trivially_copyable(Class c)
{
    if (get_record(c).copies == ClassCopies::Other)
        get_record(c).copies = ClassCopies::Trivial;
}

void Context::set_default_constructible(Class c, bool constructible)
{
    get_record(c).default_constructible_known = true;
    get_record(c).default_constructible = constructible;
}

void Context::mark_initializers_name_place(Class c)
{
    get_record(c).initializers_name_place = true;
}

void Context::mark_constructed(Class c, Location at, ObjectUse use)
{
    /* ([temp.inst]/4: a templated entity's own definition makes no object:
       each instantiation of it does) */
    if (!c.is_defined() || scope().is_templated())
        return;
    /* [temp.inst]/11 leaves it open; [impl.clang]: a trivial destructor is
       not called, and needs no virtual table */
    bool trivially_destroyed = !c.has_nontrivial_destructor();
    if (trivially_destroyed && use == ObjectUse::Destroyed)
        return;
    bool made = use != ObjectUse::Destroyed && !get_record(c).constructed;
    bool destroyed = use != ObjectUse::Made && !get_record(c).destroyed;
    if (!made && !destroyed)
        return;
    if (within.in_default_argument) {
        argument_objects.append({.class_ = c, .at = at, .use = use});
        return;
    }
    if (made)
        get_record(c).constructed = true;
    if (destroyed)
        get_record(c).destroyed = true;
    constructed_classes.append({.class_ = c, .at = at, .use = use});
    /* (the subobjects with the first; a constructor or destructor defined
       later marks them itself: where one is another unit's, the other alone
       does here) */
    if (made && !c.is_constructed_elsewhere()) {
        /* ([class.base.init]/12: a constructor destroys them where it throws;
           one that nothing here is known to call, as in the copy elision of
           a member's `T T::make()`, does not: flang's IntrinsicProcTable,
           whose destructor alone sees its unique_ptr's class) */
        ObjectUse of_subobjects = ObjectUse::MadeAndDestroyed;
        if (c.is_destroyed_elsewhere())
            of_subobjects = ObjectUse::Made;
        mark_subobjects(c, of_subobjects);
    } else if (destroyed && !trivially_destroyed && !c.is_destroyed_elsewhere())
        mark_subobjects(c, ObjectUse::Destroyed);
}

void Context::default_argument_objects(Expression argument, uint32_t first)
{
    uint32_t count = argument_objects.size() - first;
    if (count)
        objects_of_argument.insert_or_assign(
            argument.index(),
            argument_object_runs.append({.first = first, .count = count}));
}

void Context::default_argument_used(Expression argument)
{
    auto known = objects_of_argument.find(argument.index());
    if (known == objects_of_argument.end())
        return;
    ObjectRun run = argument_object_runs[known->second];
    for (uint32_t i = run.first; i < run.first + run.count; i++) {
        /* (a copy: another default argument's adds to them) */
        ConstructedClass made = argument_objects[i];
        if (made.default_constructor)
            mark_default_constructor_used(made.class_, made.at);
        else
            mark_constructed(made.class_, made.at, made.use);
    }
}

void Context::mark_subobjects(Class c, ObjectUse use)
{
    for (BaseClass base : c.bases())
        mark_constructed(base.base, Declaration(c).where(), use);
    for (Declaration d : c.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        if (auto inner = member->type().element_type().as_class())
            mark_constructed(*inner, Declaration(c).where(), use);
    }
}

void Context::mark_default_constructor_used(Class c, Location at)
{
    /* (as mark_constructed: in a template's pattern nothing is made) */
    if (!c.is_defined() || scope().is_templated() ||
        !c.default_constructor_is_implicit())
        return;
    if (within.in_default_argument) {
        argument_objects.append({.class_ = c,
                                 .at = at,
                                 .use = ObjectUse::Made,
                                 .default_constructor = true});
        return;
    }
    mark_constructed(c, at, ObjectUse::Made);
    if (get_record(c).default_constructor_used)
        return;
    get_record(c).default_constructor_used = true;
    /* (mark_constructed goes on where `c` declares no other constructor) */
    if (c.is_constructed_elsewhere() || c.is_destroyed_elsewhere())
        mark_subobjects(c, ObjectUse::MadeAndDestroyed);
    mark_subobjects_defaulted(c);
}

void Context::mark_subobjects_defaulted(Class c)
{
    Location at = Declaration(c).where();
    for (BaseClass base : c.bases())
        mark_default_constructor_used(base.base, at);
    if (c.key() == ClassKey::Union)
        return;
    for (Declaration d : c.members()) {
        auto member = d.as_data_member();
        if (!member || member->has_default_initializer())
            continue;
        if (auto inner = member->type().element_type().as_class())
            mark_default_constructor_used(*inner, at);
    }
}

bool Context::mark_default_constructed(Class c)
{
    bool known = get_record(c).default_constructed;
    get_record(c).default_constructed = true;
    return !known;
}

bool Context::mark_virtual_bases_asked(Class c)
{
    bool known = get_record(c).virtual_bases_asked;
    get_record(c).virtual_bases_asked = true;
    return !known;
}

void Context::refuse_default_construction(Class c)
{
    get_record(c).default_construction_refused = true;
}

void Context::set_default_construction(Class c, Expression call)
{
    get_record(c).default_construction = call.index();
}

void Context::set_selected_default_constructor(Class c, Function selected)
{
    storage.selected_default_constructors.insert_or_assign(c.index(),
                                                           selected.index());
}

void Context::set_deallocation(Class c, const DestructorDeallocation &chosen)
{
    Storage::ClassRecord &record = get_record(c);
    record.deallocation_chosen = true;
    record.deallocation_parameters = chosen.parameters;
    if (chosen.function)
        record.deallocation = chosen.function->index();
}

void Context::set_array_deallocation(Class c,
                                     const DestructorDeallocation &chosen)
{
    array_deallocations.insert_or_assign(c.index(), chosen);
}

Optional<DestructorDeallocation> Context::array_deallocation(Class c) const
{
    return kept_in(array_deallocations, c.index());
}

void Context::set_exception_copy(Class c, Expression copy)
{
    exception_copies.insert_or_assign(c.index(), copy);
}

Optional<Expression> Context::exception_copy(Class c) const
{
    return kept_in(exception_copies, c.index());
}

void Context::mark_deallocation_missing(Class c)
{
    get_record(c).deallocation_missing = true;
    get_record(c).restricted_destructor = true;
}

uint32_t Context::constructed_count() const
{
    return constructed_classes.size();
}

ConstructedClass Context::constructed(uint32_t i) const
{
    return constructed_classes[i];
}

/* (the records to change in place: the owner checked by the context) */
auto &Class::mutable_record(Context &context)
{
    return context.get_record(*this);
}

auto &DataMember::mutable_record(Context &context)
{
    return context.get_record(*this);
}

void Class::mark_aggregate_despite_constructors(Context &context)
{
    mutable_record(context).aggregate_despite_constructors = true;
}

void Class::record_properties(Context &context, const ClassProperties &found)
{
    auto &record = mutable_record(context);
    record.standard_layout = found.standard_layout;
    record.abstract = found.abstract;
    record.nontrivial_default_constructor =
        found.nontrivial_default_constructor;
    record.nontrivial_copy = found.nontrivial_copy;
    record.nontrivial_destructor = found.nontrivial_destructor;
    record.restricted_destructor = found.restricted_destructor;
    record.undestroyable_subobject = found.undestroyable_subobject;
    record.assignment_declared = found.declares_assignment;
    record.nonconstexpr_destructor = !found.constexpr_destructor;
    record.nonconstexpr_default_constructor =
        !found.constexpr_default_constructor;
    record.nothrow_destruction = found.nothrow_destruction;
    record.nonliteral = !found.literal;
    record.structural = found.structural;
}

void Class::record_layout(Context &context, const LaidOutClass &laid_out)
{
    auto &record = mutable_record(context);
    record.size = laid_out.size;
    record.alignment = laid_out.alignment;
    record.natural_alignment =
        static_cast<uint8_t>(std::countr_zero(laid_out.natural_alignment));
    record.data_size = laid_out.data_size;
    record.pod_for_layout = laid_out.pod_for_layout;
    record.largest_empty = laid_out.largest_empty;
    record.nonvirtual_size = laid_out.nonvirtual_size;
    record.nonvirtual_alignment = laid_out.nonvirtual_alignment;
    record.required_alignment =
        static_cast<uint8_t>(std::countr_zero(laid_out.required_alignment));
    record.ends_with_empty = laid_out.ends_with_empty;
    record.leads_with_empty = laid_out.leads_with_empty;
    record.leading_table_pointer = laid_out.leading_table_pointer;
    if (has_virtual_bases())
        context.storage.bases[record.first_virtual_base].base_table_pointer =
            laid_out.base_table_pointer;
}

void Class::keep_tail_padding(Context &context)
{
    auto &record = mutable_record(context);
    record.pod_for_layout = true;
    record.data_size = record.size;
    record.nonvirtual_size = record.size;
}

void Class::place_unnamed_bit_field(Context &context, UnnamedBitFieldIndex at,
                                    uint64_t bit) const
{
    check_element(stored_in(context.storage));
    context.storage.unnamed_bit_fields[at].bit_offset =
        static_cast<uint32_t>(std::min<uint64_t>(bit, UINT32_MAX));
}

void Class::instantiate_from(Context &context, Class pattern,
                             Optional<Specialization> arguments)
{
    auto &record = mutable_record(context);
    record.instantiation_pattern = pattern.index();
    if (arguments)
        record.instantiation_arguments = arguments->index();
    /* (its template perhaps only declared when it was named) */
    record.key = pattern.key();
    /* (a member the template lacks, every instantiation lacks) */
    record.member_refused = context.get_record(pattern).member_refused;
    record.member_initialized = context.get_record(pattern).member_initialized;
}

void Class::become_anonymous(Context &context, Declaration object) const
{
    context.get_record(*this).anonymous_object = object.index();
}

void Class::defined_with(Context &context, ClassKey key)
{
    mutable_record(context).key = key;
}

void Class::add_dependent_bases(
    Context &context, const ScratchFrame<DependentBaseRecord> &bases) const
{
    auto &record = context.get_record(*this);
    record.first_dependent_base = context.storage.dependent_bases.next();
    record.dependent_base_count = bases.size();
    for (DependentBaseRecord base : bases)
        context.storage.dependent_bases.append(base);
}

void BaseClass::place(Context &context, uint64_t at) const
{
    check_element(base.stored_in(context.storage));
    context.storage.bases[record].offset = at;
}

void BaseClass::displace_construction(Context &context) const
{
    check_element(base.stored_in(context.storage));
    context.storage.bases[record].construction_displacement = true;
}

void DataMember::place(Context &context, uint64_t at)
{
    auto &record = mutable_record(context);
    record.value = at;
}

void DataMember::place_bit_field(Context &context, uint64_t unit, uint8_t shift)
{
    auto &record = mutable_record(context);
    record.value = unit;
    record.bit_shift = shift;
}

void Context::make_flexible_array(Class c)
{
    storage.classes[storage.declarations[c.index()].detail.class_record()]
        .flexible_array = true;
}

} // namespace cplusplus::sema

} // extern "C++"
