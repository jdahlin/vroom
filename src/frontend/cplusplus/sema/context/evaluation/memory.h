/*
 * memory.h: the objects of constant evaluation (doc/PLAN-sema-constexpr.md,
 * "Memory").  An object is a block of bytes laid out as the target lays it
 * out, a mask with a bit for each bit of them that has a value, and the
 * active member of each union in it.  A pointer in it is a ConstantAddress,
 * little-endian as every other value.  So a subobject is an offset, a copy
 * is a memcpy, and a variable's constant value is its static data.
 */
#pragma once

namespace cplusplus::sema
{

/* a block of an arena: `size` bytes at `at`, then their mask, then the
   active member of each union (1 the first; 0: none) */
struct ConstantBlock {
    uint32_t at = 0;
    uint32_t size = 0;
    uint32_t unions = 0;
    StoredType type;
};

/* a block in place: valid until the next object is made */
struct ConstantView {
    uint8_t *bytes = {};
    uint8_t *mask = {};
    uint16_t *active = {};
    uint32_t size = 0;
    uint32_t unions = 0;
    StoredType type;
};

class ConstantMemory
{
  public:
    /* HACK: what outlives an evaluation: append-only, the threads' together */
    struct Lasting {
        OwnedArray<uint64_t> bytes;
        OwnedArray<ConstantBlock> blocks;
        OwnedArray<Optional<DeclarationIndex>> owners;
        OwnedArray<StoredType> infos;
    };
    void hack_share(ConstantMemory &with)
    {
        lasting = with.lasting;
    }
    void hack_reserve()
    {
        lasting->bytes.reserve(lasting->bytes.size() + (1u << 20));
        lasting->blocks.reserve(lasting->blocks.size() + (1u << 18));
        lasting->owners.reserve(lasting->owners.size() + (1u << 18));
        lasting->infos.reserve(lasting->infos.size() + (1u << 14));
    }
    /* an object of the evaluation, on a stack: a variable or a parameter
       of an active call, or a temporary */
    struct Object {
        ConstantBlock block;
        uint32_t serial = 0;
        /* a const object, once initialized ([dcl.type.cv]/4) */
        bool read_only = false;
        /* its destructor runs where its scope or full-expression ends */
        bool destroyed = false;
        /* [class.temporary]/6: a temporary that lives as long as the
           object bound to it */
        bool extended = false;
        /* ... by a reference in an object written T{...}, which no
           reference is bound to (Evaluator::ExtendedIn) */
        bool in_written_object = false;
        /* [class.temporary]/4: one that ends with its full-expression */
        bool temporary = false;
        /* 1 more than its kept block, once it has one */
        uint32_t kept = 0;
        /* [class.inhctor.init]: a parameter that is another's object */
        Optional<ConstantAddress> alias;
    };
    /* where the stack is: what is above goes when an evaluation, a scope
       or a full-expression ends */
    uint32_t top() const
    {
        return objects.size();
    }
    /* a new object of `size` bytes without a value; none past what a
       serial can number */
    Optional<ConstantAddress> push(StoredType type, uint32_t size,
                                   uint32_t unions,
                                   Optional<DeclarationIndex> name);
    void truncate(uint32_t mark);
    void name(uint32_t at, DeclarationIndex variable)
    {
        names[at] = variable;
    }
    void unname(uint32_t at)
    {
        names[at] = none_value;
    }
    /* the variable the object is, when it is one */
    /* [basic.life]: the subobject in `size` bytes of `object` from `offset`
       on is destroyed, or begins again */
    void end_part(uint32_t object, uint32_t offset, uint32_t size,
                  Optional<DeclarationIndex> of_class)
    {
        ended_parts.append({.object = object,
                            .offset = offset,
                            .end = offset + size,
                            .of_class = of_class});
    }
    void begin_part(uint32_t object, uint32_t offset, uint32_t size)
    {
        uint32_t kept = 0;
        for (EndedPart part : ended_parts)
            if (part.object != object || part.offset < offset ||
                part.end > offset + size)
                ended_parts[kept++] = part;
        ended_parts.resize(kept);
    }
    /* [class.union]/6: a member of the union `of_class` begins: the
       ones destroyed before it, larger ones too, are no more in its storage */
    void begin_variant(uint32_t object, uint32_t offset, uint32_t size,
                       Optional<DeclarationIndex> of_class)
    {
        uint32_t kept = 0;
        for (EndedPart part : ended_parts) {
            bool inside = part.object == object && part.offset >= offset &&
                          part.end <= offset + size;
            bool whole = part.offset == offset && part.end == offset + size;
            if (!inside || (whole && part.of_class == of_class))
                ended_parts[kept++] = part;
        }
        ended_parts.resize(kept);
    }
    /* whether a subobject of `size` bytes there, of the class or of none, is
       destroyed */
    bool subobject_ended(uint32_t object, uint32_t offset, uint32_t size,
                         Optional<DeclarationIndex> of_class) const
    {
        bool ended = false;
        for (const EndedPart &part : ended_parts)
            ended = ended ||
                    (part.object == object && part.offset == offset &&
                     part.end == offset + size && part.of_class == of_class);
        return ended;
    }
    /* [class.union]/6: a variant member destroyed is made again, with what
       is in it (the union it may fill is none of its parts) */
    void restart_part(uint32_t object, uint32_t offset, uint32_t size,
                      Optional<DeclarationIndex> of_class)
    {
        if (!subobject_ended(object, offset, size, of_class))
            return;
        uint32_t kept = 0;
        for (EndedPart part : ended_parts) {
            bool inside = part.object == object && part.offset >= offset &&
                          part.end <= offset + size;
            bool whole = part.offset == offset && part.end == offset + size;
            if (!inside || (whole && part.of_class != of_class))
                ended_parts[kept++] = part;
        }
        ended_parts.resize(kept);
    }
    /* ... the union `of_class` there, or an object around it (not a member of
       it alone) */
    bool union_ended(uint32_t object, uint32_t offset, uint32_t size,
                     Optional<DeclarationIndex> of_class) const
    {
        bool ended = false;
        for (const EndedPart &part : ended_parts) {
            bool around = part.object == object && part.offset <= offset &&
                          part.end >= offset + size;
            bool whole = part.offset == offset && part.end == offset + size;
            ended = ended || (around && (!whole || part.of_class == of_class));
        }
        return ended;
    }
    bool any_part_ended() const
    {
        return !ended_parts.empty();
    }
    /* whether those bytes are of a destroyed subobject */
    bool part_ended(uint32_t object, uint32_t offset, uint32_t size) const
    {
        bool ended = false;
        for (const EndedPart &part : ended_parts)
            ended = ended || (part.object == object && part.offset <= offset &&
                              part.end > offset && part.end >= offset + size);
        return ended;
    }
    Optional<DeclarationIndex> named_by(uint32_t at) const
    {
        if (at & heap_bit)
            return none_value;
        return names[at];
    }
    /* the innermost object of `variable` from `base` on */
    Optional<uint32_t> named(DeclarationIndex variable, uint32_t base) const
    {
        for (uint32_t i = names.size(); i-- > base;)
            if (names[i] == variable)
                return i;
        return none_value;
    }
    Object &operator[](uint32_t at)
    {
        if (at & heap_bit)
            return allocations[at & ~heap_bit].object;
        return objects[at];
    }
    ConstantAddress address(uint32_t at) const
    {
        return ConstantAddress::of_object(objects[at].serial);
    }
    /* where the object with this serial is, while it lives */
    Optional<uint32_t> find(uint32_t serial) const
    {
        if (serial >= places.size() || !places[serial])
            return none_value;
        return places[serial] - 1;
    }
    /* its lifetime ends, its place on the stack kept */
    void end(uint32_t at)
    {
        places[(*this)[at].serial] = 0;
    }
    /* whether the object with this serial was allocated and is deleted */
    bool deleted(uint32_t serial) const
    {
        bool found = false;
        for (const Allocation &allocation : allocations)
            found = found || allocation.object.serial == serial;
        return found && !places[serial];
    }
    /* the type of the object on the stack with this serial, when its
       lifetime ended */
    Optional<StoredType> type_ended(uint32_t serial) const
    {
        for (const Object &object : objects)
            if (object.serial == serial && !places[serial])
                return object.block.type;
        return none_value;
    }
    /* [basic.life]: an object on the stack whose lifetime ended, its
       place still there, begins again */
    void revive(uint32_t serial)
    {
        for (uint32_t i = 0; i < objects.size(); i++)
            if (objects[i].serial == serial)
                places[serial] = i + 1;
    }
    ConstantView view(uint32_t at)
    {
        if (at & heap_bit)
            return view(heap, allocations[at & ~heap_bit].object.block);
        return view(stack, objects[at].block);
    }

    /* [expr.new]: storage a new-expression allocated: an object apart from
       the stack, which a delete-expression ends */
    struct Allocation {
        Object object;
        /* the new-expression's */
        ExpressionIndex made;
        bool array = false;
        /* its destructor runs */
        bool deleting = false;
        /* [basic.life]: a destructor named ended the object, not the storage */
        bool destroyed = false;
        /* [allocator.members]: std::allocator's storage, `elements` objects
           of `stride` bytes whose lifetimes begin one by one */
        bool storage = false;
        uint32_t elements = 0;
        uint32_t stride = 0;
        uint32_t lifetimes = 0;
    };
    /* a new one, its place as find() gives it (none: as push) */
    Optional<ConstantAddress> allocate(StoredType type, uint32_t size,
                                       uint32_t unions, ExpressionIndex made,
                                       bool array);
    static bool allocated(uint32_t at)
    {
        return (at & heap_bit) != 0;
    }
    Allocation &allocation(uint32_t at)
    {
        return allocations[at & ~heap_bit];
    }
    /* the storage just allocated: none of its objects is alive */
    void make_storage(uint32_t at, uint32_t elements, uint32_t stride)
    {
        Allocation &made = allocation(at);
        made.storage = true;
        made.elements = elements;
        made.stride = stride;
        memset(lifetimes.extend(elements), 0, elements);
    }
    /* the element of storage that byte `offset` is in, when the object at
       `at` is one */
    Optional<uint32_t> element_of(uint32_t at, uint32_t offset)
    {
        if (!allocated(at) || !allocation(at).storage ||
            !allocation(at).stride ||
            offset / allocation(at).stride >= allocation(at).elements)
            return none_value;
        return offset / allocation(at).stride;
    }
    uint8_t &lifetime(uint32_t at, uint32_t element)
    {
        return lifetimes[allocation(at).lifetimes + element];
    }
    uint32_t allocation_count() const
    {
        return allocations.size();
    }
    /* [expr.const]/5.17: the first from `mark` on that still lives */
    Optional<ExpressionIndex> leaked(uint32_t mark) const
    {
        for (uint32_t i = mark; i < allocations.size(); i++)
            if (places[allocations[i].object.serial])
                return allocations[i].made;
        return none_value;
    }
    /* an evaluation's end: what it allocated goes */
    void release(uint32_t mark);
    /* the blocks that outlive their evaluation: a constant variable's
       value and the temporaries it extends */
    uint32_t keep(uint32_t object);
    /* [class.temporary]/6: the variable in whose initialization the block
       was kept: a temporary's lifetime, and its symbol, are of it */
    void own(uint32_t block, DeclarationIndex variable)
    {
        HackTypeLock hack;
        while (lasting->owners.size() <= block)
            lasting->owners.append(none_value);
        if (!lasting->owners[block])
            lasting->owners[block] = variable;
    }
    Optional<DeclarationIndex> owner(uint32_t block) const
    {
        if (block >= lasting->owners.size())
            return none_value;
        return lasting->owners[block];
    }
    ConstantView kept(uint32_t block)
    {
        return view(lasting->bytes, lasting->blocks[block]);
    }

    /* [expr.typeid]/1: the number of the type_info object of `type`, one of
       each type for the translation unit's addresses of them */
    uint32_t type_info_number(StoredType type)
    {
        HackTypeLock hack;
        for (uint32_t i = 0; i < lasting->infos.size(); i++)
            if (lasting->infos[i] == type)
                return i;
        lasting->infos.append(type);
        return lasting->infos.size() - 1;
    }
    StoredType type_info_of(uint32_t number) const
    {
        return lasting->infos[number];
    }

    /* [impl.clang] a pointer that is a number (static data's fold), by
       its index; equal numbers have one */
    uint32_t number_index(uint64_t number)
    {
        for (uint32_t i = 0; i < numbers.size(); i++)
            if (numbers[i] == number)
                return i;
        numbers.append(number);
        return numbers.size() - 1;
    }
    uint64_t number_at(uint32_t i) const
    {
        return numbers[i];
    }
    /* (a number lives for the fold of one leaf: the search above is of a
       leaf's numbers, not of a table's) */
    void forget_numbers()
    {
        numbers.clear();
    }

    /* A target whose pointer has fewer bytes than a ConstantAddress (wasm32,
       four): an object's bytes hold, in a pointer's place, the number the
       address has in a table, 0 the null pointer's.  Equal addresses have
       one number, so that bytes are equal where the values are; a pointer
       to data member, whose value has an offset above 32 bits, is held so
       too.  (The table lasts as the kept blocks do, whose bytes name it.) */
    void narrow_addresses()
    {
        narrow = true;
    }
    /* what an object's bytes hold of the address or member `value` */
    uint64_t held_address(uint64_t value)
    {
        if (!narrow || !value)
            return value;
        auto [at, added] = narrow_numbers.try_emplace(value, 0U);
        if (added) {
            narrow_values.append(value);
            at->second = narrow_values.size();
        }
        return at->second;
    }
    /* the address or member an object's bytes hold as `held` */
    uint64_t address_held(uint64_t held) const
    {
        auto number = static_cast<uint32_t>(held);
        if (!narrow || !number || number > narrow_values.size())
            return held;
        return narrow_values[number - 1];
    }

    /* the bytes a pointer has in an object */
    uint32_t address_bytes() const
    {
        if (narrow)
            return 4;
        return 8;
    }
    /* the address the pointer at `bytes` of an object is */
    uint64_t address_at(const uint8_t *bytes) const
    {
        uint64_t held = 0;
        memcpy(&held, bytes, address_bytes());
        return address_held(held);
    }
    /* ... given `value` */
    void hold_address(uint8_t *bytes, uint64_t value)
    {
        uint64_t held = held_address(value);
        memcpy(bytes, &held, address_bytes());
    }

    /* one evaluation inside another (a variable's initializer) leaves the
       serials alone; the outermost starts them again */
    uint32_t evaluations = 0;
    /* the string-literals evaluated */
    uint32_t strings = 0;
    void restart();

  private:
    Lasting own_lasting;
    Lasting *lasting = &own_lasting;
    static constexpr uint32_t heap_bit = 1U << 31;
    static ConstantView view(OwnedArray<uint64_t> &arena,
                             const ConstantBlock &block)
    {
        uint64_t *first = arena.data() + block.at;
        uint64_t *mask = first + words(block.size);
        void *bytes = first;
        void *initialized = mask;
        void *active = mask + words(block.size);
        return {.bytes = static_cast<uint8_t *>(bytes),
                .mask = static_cast<uint8_t *>(initialized),
                .active = static_cast<uint16_t *>(active),
                .size = block.size,
                .unions = block.unions,
                .type = block.type};
    }
    static uint32_t words(uint32_t bytes)
    {
        return (bytes + 7) / 8;
    }
    static uint32_t footprint(uint32_t size, uint32_t unions)
    {
        return 2 * words(size) + words(2 * unions);
    }
    struct EndedPart {
        uint32_t object = 0, offset = 0, end = 0;
        /* (a union and its member may be the same bytes) */
        Optional<DeclarationIndex> of_class;
    };
    OwnedArray<EndedPart> ended_parts;
    /* (in step: names apart, so that looking for one reads nothing else) */
    OwnedArray<Object> objects;
    OwnedArray<Optional<DeclarationIndex>> names;
    OwnedArray<uint64_t> stack;
    OwnedArray<Allocation> allocations;
    OwnedArray<uint64_t> heap;
    /* by serial: 1 more than the object's place, 0 of one that has ended */
    OwnedArray<uint32_t> places;
    OwnedArray<uint64_t> numbers;
    OwnedArray<uint8_t> lifetimes;
    bool narrow = false;
    OwnedArray<uint64_t> narrow_values;
    unordered_map<uint64_t, uint32_t> narrow_numbers;
};

} // namespace cplusplus::sema
