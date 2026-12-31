/*
 * memory.cpp: the objects of constant evaluation (memory.h).
 */
module;

#include <stddef.h>
#include <stdint.h>
#include <string.h>

module cplusplus;

import :internal;
import :context;

extern "C++" {

namespace cplusplus::sema
{

Optional<ConstantAddress> ConstantMemory::push(StoredType type, uint32_t size,
                                               uint32_t unions,
                                               Optional<DeclarationIndex> name)
{
    uint32_t serial = places.size();
    uint32_t at = stack.size();
    uint32_t wanted = footprint(size, unions);
    if (serial > ConstantAddress::index_mask || wanted > UINT32_MAX / 2 - at)
        return none_value;
    /* (the bytes of an object without a value are zero too: padding is
       static data's, [dcl.init]/6) */
    /* (an array of no elements has no bytes) */
    if (wanted)
        memset(stack.extend(wanted), 0, size_t{wanted} * 8);
    objects.append(
        {.block = {.at = at, .size = size, .unions = unions, .type = type},
         .serial = serial});
    names.append(name);
    places.append(objects.size());
    return ConstantAddress::of_object(serial);
}

void ConstantMemory::truncate(uint32_t mark)
{
    if (mark == objects.size())
        return;
    for (uint32_t i = mark; i < objects.size(); i++)
        places[objects[i].serial] = 0;
    stack.truncate(objects[mark].block.at);
    objects.truncate(mark);
    names.truncate(mark);
}

Optional<ConstantAddress>
ConstantMemory::allocate(StoredType type, uint32_t size, uint32_t unions,
                         ExpressionIndex made, bool array)
{
    uint32_t serial = places.size();
    uint32_t at = heap.size();
    uint32_t wanted = footprint(size, unions);
    if (serial > ConstantAddress::index_mask || wanted > UINT32_MAX / 2 - at)
        return none_value;
    if (wanted)
        memset(heap.extend(wanted), 0, size_t{wanted} * 8);
    places.append(heap_bit | (allocations.size() + 1));
    allocations.append(
        {.object =
             {.block = {.at = at, .size = size, .unions = unions, .type = type},
              .serial = serial},
         .made = made,
         .array = array,
         .lifetimes = lifetimes.size()});
    return ConstantAddress::of_object(serial);
}

void ConstantMemory::release(uint32_t mark)
{
    if (mark == allocations.size())
        return;
    for (uint32_t i = mark; i < allocations.size(); i++)
        places[allocations[i].object.serial] = 0;
    heap.truncate(allocations[mark].object.block.at);
    lifetimes.truncate(allocations[mark].lifetimes);
    allocations.truncate(mark);
}

uint32_t ConstantMemory::keep(uint32_t object)
{
    if (objects[object].kept)
        return objects[object].kept - 1;
    HackTypeLock hack;
    ConstantBlock block = objects[object].block;
    uint32_t wanted = footprint(block.size, block.unions);
    uint32_t from = block.at;
    block.at = lasting->bytes.size();
    if (wanted)
        memcpy(lasting->bytes.extend(wanted), stack.data() + from,
               size_t{wanted} * 8);
    lasting->blocks.append(block);
    objects[object].kept = lasting->blocks.size();
    return lasting->blocks.size() - 1;
}

void ConstantMemory::restart()
{
    if (!objects.empty())
        return;
    places.clear();
    ended_parts.clear();
}

} // namespace cplusplus::sema

} // extern "C++"
