/*
 * class.cpp: what a class's layout establishes of the class, its bases
 * and its data members (model/class.h's mutations), written in the
 * context's storage.  Where each goes is ClassLayout's to decide
 * (class-layout.h).
 */
#include "context.h"

namespace cplusplus::sema2
{

/* (the records to change in place: the owner checked by the context) */
auto &Class::mutable_record(Context &context)
{
    return context.get_record(*this);
}

auto &DataMember::mutable_record(Context &context)
{
    return context.get_record(*this);
}

void Class::record_layout(Context &context, const LaidOutClass &laid_out)
{
    auto &record = mutable_record(context);
    record.size = laid_out.size;
    record.alignment = laid_out.alignment;
    record.data_size = laid_out.data_size;
    record.pod_for_layout = laid_out.pod_for_layout;
    record.holds_empty = laid_out.holds_empty;
}

void BaseClass::place(Context &context, uint64_t at) const
{
    check_element(base.stored_in(context.storage));
    context.storage.bases[record].offset = at;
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

} // namespace cplusplus::sema2
