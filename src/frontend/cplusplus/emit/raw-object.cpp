/* raw-object.cpp: a constant-initialized object as its bytes, from the analysis alone (raw-object.h) */
#include <algorithm>

#include "frontend/cplusplus/c-headers.h"
#include "../cplusplus-internal.h"
#include "frontend/cplusplus/constant-data.h"
#include "frontend/cplusplus/string-literal-data.h"

namespace cplusplus
{

static bool is_character_type(FundamentalType f)
{
    switch (f) {
    case FundamentalType::Char:
    case FundamentalType::SignedChar:
    case FundamentalType::UnsignedChar:
    case FundamentalType::Char8T:
    case FundamentalType::Char16T:
    case FundamentalType::Char32T:
    case FundamentalType::WcharT:
        return true;
    default:
        return false;
    }
}

/*
 * [basic.start.static]/2: a constant-initialized object of scalar types is
 * its bytes, as the target stores them (both targets are little-endian),
 * with no C node.  Written at `base` in `bytes`
 * (zeros already): a constant integer, enumeration, bool, float or double; a
 * Zero value; an array of such; a null pointer, a plain class of such (no virtual bases or
 * functions, no union, no bit-field, no const member).  False for anything
 * else, with `bytes` to be dropped.
 */
/* an integer or enumeration type */
static bool integral_type(const Type &r)
{
    return r.kind == Type::Kind::Enumeration ||
           (r.kind == Type::Kind::Fundamental &&
            fundamental_type_is_integral(r.fundamental));
}

bool ConstantData::bytes_of(SemanticIndex index, QualifiedType object,
                            uint64_t base, EntityIndex complete, uint64_t at,
                            OwnedArray<uint8_t> &bytes,
                            OwnedArray<RawObjectRelocation> &relocations)
{
    const SemanticNode &n = node(index);
    const struct Type &r = record(object);
    /* a reference member is laid out as a pointer ([abi:class-types]) */
    uint64_t size = analysis.pointer_size();
    if (r.kind != Type::Kind::LvalueReference &&
        r.kind != Type::Kind::RvalueReference)
        size = analysis.size_of_type(object);
    /* [atomics.types.generic]: _Atomic(T) of a lock-free size has T's bytes */
    if (r.kind == Type::Kind::Atomic &&
        size == analysis.size_of_type(r.operand))
        return bytes_of(index, r.operand, base, complete, at, bytes,
                        relocations);
    if (base + size > bytes.size())
        return false;
    if (n.kind == SemanticNode::Kind::Zero) {
        /* (a dynamic class's zero value is not zero bits: its table pointer) */
        if (r.kind == Type::Kind::ClassType)
            return !analysis.dynamic_of(analysis.class_of(r.entity));
        return r.kind == Type::Kind::Fundamental ||
               r.kind == Type::Kind::Enumeration ||
               r.kind == Type::Kind::Pointer ||
               r.kind == Type::Kind::PointerToMember ||
               r.kind == Type::Kind::Array;
    }
    if (n.kind == SemanticNode::Kind::InitializerList) {
        ScopedValue<bool> list(
            parenthesized,
            parenthesized ||
                n.as<SemanticNode::Kind::InitializerList>().parenthesized());
        NodeList items = analysis.semantics.nodes(
            n.as<SemanticNode::Kind::InitializerList>().elements_first());
        /* ([ext:gnu_vector_size], [ext:clang_ext_vector_type]: lanes in order, as
           an array's elements; lanes left out are zero) */
        /* ([ext:clang_ext_vector_type]: a bool vector holds a bit per lane) */
        if (r.kind == Type::Kind::ExtVector &&
            record(r.operand).kind == Type::Kind::Fundamental &&
            record(r.operand).fundamental == FundamentalType::Bool) {
            for (uint32_t i = 0;
                 i <
                 n.as<SemanticNode::Kind::InitializerList>().elements_count();
                 i++) {
                OwnedArray<uint8_t> lane;
                OwnedArray<RawObjectRelocation> none;
                lane.append(0);
                if (!bytes_of(items[i], r.operand, 0, {}, 0, lane, none))
                    return false;
                if (lane[0] && base + i / 8 < bytes.size())
                    bytes[base + i / 8] |= static_cast<uint8_t>(1U << (i % 8));
            }
            return true;
        }
        if (r.kind == Type::Kind::Array || r.kind == Type::Kind::Vector ||
            r.kind == Type::Kind::ExtVector) {
            QualifiedType element = r.operand;
            uint64_t stride = analysis.size_of_type(element);
            uint32_t element_count =
                n.as<SemanticNode::Kind::InitializerList>().elements_count();
            if (element_count && !stride)
                return false;
            for (uint32_t i = 0;
                 i <
                 n.as<SemanticNode::Kind::InitializerList>().elements_count();
                 i++)
                if (!bytes_of(items[i], element, base + i * stride, {}, 0,
                              bytes, relocations))
                    return false;
            return true;
        }
        if (r.kind != Type::Kind::ClassType)
            return false;
        const Entity &x = analysis.entity_table[r.entity];
        if (x.details().virtual_base_count)
            return false;
        if (x.union_) {
            /* the active member's value alone, the rest of the bytes zero */
            if (n.as<SemanticNode::Kind::InitializerList>().elements_count() >
                    1 ||
                analysis.dynamic_of(analysis.class_of(r.entity)) ||
                x.details().base_count)
                return false;
            if (!n.as<SemanticNode::Kind::InitializerList>().elements_count())
                return true;
            for (uint64_t i = 0; i < size; i++)
                bytes[base + i] = 0;
            EntityIndex active;
            if (n.as<SemanticNode::Kind::InitializerList>().union_member())
                active = n.entity_a();
            if (!active) {
                for (uint32_t i = 0; i < x.member_count && !active; i++)
                    if (analysis.initializer_member(analysis.field_of(
                            analysis.class_members[x.first_member + i])))
                        active = analysis.class_members[x.first_member + i];
            }
            if (!active)
                return false;
            const Entity &m = analysis.entity_table[active];
            /* (the active member's own null pointers to data members: the
               zeroing took the first member's) */
            return !m.bit_field && null_member_pointers(m.type, base, bytes) &&
                   bytes_of(items[0], m.type, base, {}, 0, bytes, relocations);
        }
        if (n.as<SemanticNode::Kind::InitializerList>().union_member())
            return false;
        if (!complete) {
            complete = r.entity;
            at = 0;
        }
        /* [basic.start.static]/2, [abi:class-types]: a constant dynamic
           object's table pointer is part of its value: the address point,
           in the complete object's table, of the group at this subobject */
        Optional<const DynamicClass &> dynamic =
            analysis.dynamic_of(analysis.class_of(r.entity));
        if (dynamic && !dynamic->primary_base) {
            if (analysis.entity_table[complete].details().virtual_base_count)
                return false;
            Optional<const DynamicClass &> whole =
                analysis.dynamic_of(analysis.class_of(complete));
            uint32_t group = 0;
            while (group < whole->group_count &&
                   analysis.vtable_groups[whole->first_group + group].offset !=
                       at)
                group++;
            if (group == whole->group_count)
                return false;
            TableSpec t;
            t.k = analysis.class_of(complete);
            t.layout = t.k;
            TableShape sh;
            vtable_layout.table_shape(t, sh);
            relocations.append(
                {.offset = static_cast<uint32_t>(base),
                 .target = {.kind = RawObjectTarget::Kind::VirtualTable,
                            .entity = complete,
                            .at = n.at},
                 .addend = static_cast<int64_t>(sh.points[group] * 8),
                 .size = 8});
        }
        uint32_t item = 0;
        for (uint32_t i = 0;
             item <
             n.as<SemanticNode::Kind::InitializerList>().elements_count();
             i++) {
            if (i >= x.member_count)
                return false;
            EntityIndex member = analysis.class_members[x.first_member + i];
            if (!analysis.initializer_member(analysis.field_of(member)))
                continue;
            const Entity &m = analysis.entity_table[member];
            uint64_t member_at = at + m.details().offset;
            /* (a base subobject is part of the complete object, a member
               is an object of its own) */
            EntityIndex member_complete;
            if (m.base_subobject)
                member_complete = complete;
            if (m.bit_field) {
                if (!bit_field(items[item++], m, base, bytes))
                    return false;
                continue;
            }
            if (!bytes_of(items[item++], m.type, base + m.details().offset,
                          member_complete, member_at, bytes, relocations))
                return false;
        }
        return true;
    }
    /* [ext:gnu_complex]: the real part, then the imaginary part */
    if (r.kind == Type::Kind::Complex &&
        n.kind == SemanticNode::Kind::ComplexValue) {
        uint64_t half = size / 2;
        return half &&
               bytes_of(n.as<SemanticNode::Kind::ComplexValue>().real(),
                        r.operand, base, {}, 0, bytes, relocations) &&
               bytes_of(n.as<SemanticNode::Kind::ComplexValue>().imaginary(),
                        r.operand, base + half, {}, 0, bytes, relocations);
    }
    if (r.kind == Type::Kind::PointerToMember)
        return member_pointer_bytes(index, object, base, bytes, relocations);
    /* a character array initialized by a string literal of its element's
       width: the units, then zeros (a bound short of the terminator drops
       it, [dcl.init.string]/2) */
    if (n.kind == SemanticNode::Kind::StringLiteral &&
        r.kind == Type::Kind::Array) {
        StringLiteralData data;
        string_literal_data(n, data);
        if (data.size != analysis.size_of_type(r.operand) ||
            record(r.operand).kind != Type::Kind::Fundamental ||
            !is_character_type(record(r.operand).fundamental))
            return false;
        uint64_t count = std::min<uint64_t>(data.bytes.size(), size);
        for (uint64_t i = 0; i < count; i++)
            bytes[base + i] = data.bytes[i];
        return true;
    }
    /* [dcl.init.ref]: a reference member bound to a static object is that
       object's address */
    if (r.kind == Type::Kind::LvalueReference ||
        r.kind == Type::Kind::RvalueReference) {
        if (base + analysis.pointer_size() > bytes.size())
            return false;
        if (n.kind != SemanticNode::Kind::BindReference ||
            is_glvalue(
                node(n.as<SemanticNode::Kind::BindReference>().operand())))
            return address_bytes(index, base, bytes, relocations);
        /* [class.temporary]/6: bound to a temporary, which lives as long as
           the object and is constant data as well, but for one whose
           destructor is registered at start-up, and a thread's, whose
           address is no constant; one of a parenthesized list ends with the
           initialization */
        const SemanticIndex temporary =
            n.as<SemanticNode::Kind::BindReference>().operand();
        const QualifiedType type = node(temporary).type;
        QualifiedType element;
        RawObject held;
        if (per_thread || parenthesized ||
            analysis.emitted_destructor(type, element) ||
            !as_written(type, temporary, held))
            return false;
        relocations.append(
            {.offset = static_cast<uint32_t>(base),
             .target = {.kind = RawObjectTarget::Kind::MemberTemporary,
                        .literal = index,
                        .at = n.at},
             .addend = 0,
             .size = static_cast<uint8_t>(analysis.pointer_size())});
        return true;
    }
    if (r.kind == Type::Kind::Pointer && size == 8 &&
        n.kind != SemanticNode::Kind::Constant)
        return address_bytes(index, base, bytes, relocations);
    /* a 128-bit integer: all of its bits from the evaluator */
    if (size == 16 && integral_type(r)) {
        return evaluator.wide_integer_constant(index, &bytes[base], manifest);
    }
    /* std::nullptr_t has one value, zero bits (a call's effects happen when
       the program runs) */
    if (r.kind == Type::Kind::Fundamental &&
        r.fundamental == FundamentalType::StdNullptrT)
        return size == 8 && n.evaluation == Constness::Constant;
    bool constant = n.kind == SemanticNode::Kind::Constant &&
                    n.evaluation == Constness::Constant &&
                    n.type.unqualified() == object.unqualified();
    uint64_t value = n.value;
    bool integral = r.kind == Type::Kind::Enumeration ||
                    (r.kind == Type::Kind::Fundamental &&
                     fundamental_type_is_integral(r.fundamental));
    if (!constant) {
        /* an integer the analysis evaluates (a conversion, an operator) */
        bool floating = r.kind == Type::Kind::Fundamental &&
                        (r.fundamental == FundamentalType::Float ||
                         r.fundamental == FundamentalType::Double ||
                         r.fundamental == FundamentalType::Float16 ||
                         r.fundamental == FundamentalType::Bfloat16 ||
                         r.fundamental == FundamentalType::LongDouble ||
                         r.fundamental == FundamentalType::Float128);
        /* a long double or __float128 literal that a double does not hold
           ([lex.fcon]): the bits the lexer made, in the target's format */
        if (n.kind == SemanticNode::Kind::Constant && size == 16 &&
            r.kind == Type::Kind::Fundamental &&
            (r.fundamental == FundamentalType::LongDouble ||
             r.fundamental == FundamentalType::Float128) &&
            analysis.floating_literal_at(n.at)) {
            const LiteralValue &literal = analysis.literal_value(n.at);
            common::F128U q =
                (static_cast<common::F128U>(literal.wide_bits_high) << 64) |
                literal.wide_bits_low;
            if (x86_64 && r.fundamental == FundamentalType::LongDouble) {
                std::array<uint8_t, 10> x87{};
                common::softfloat_to_x87(q, x87.data());
                for (uint32_t i = 0; i < 10; i++)
                    bytes[base + i] = x87[i];
            } else {
                for (uint32_t i = 0; i < 16; i++)
                    bytes[base + i] = static_cast<uint8_t>(q >> (8 * i));
            }
            return true;
        }
        if (n.kind == SemanticNode::Kind::Constant || (!integral && !floating))
            return false;
        /* an address converted to a 64-bit integer: its relocation */
        if (integral && size == 8 && n.kind == SemanticNode::Kind::Conversion &&
            n.conversion() == ConversionKind::PointerToIntegral) {
            SemanticIndex address =
                n.as<SemanticNode::Kind::Conversion>().operand();
            if (address_bytes(address, base, bytes, relocations))
                return true;
        }
        if (floating) {
            if (!evaluator.floating_constant(index, value, manifest)) {
                /* [basic.start.static]/3, as clang: a fold reads a const
                   floating variable */
                ConstantValue folded;
                if (evaluator.fold_constant(index, folded, manifest) !=
                        Constness::Constant ||
                    folded.kind != ConstantValue::Kind::Floating)
                    return false;
                value = std::bit_cast<uint64_t>(folded.floating);
            }
        } else if (!evaluator.integer_constant(index, value, manifest)) {
            /* (the old offsetof's distance, which only a fold evaluates) */
            ConstantValue folded;
            if (evaluator.fold_constant(index, folded, manifest) !=
                    Constness::Constant ||
                folded.kind != ConstantValue::Kind::Integer)
                return false;
            value = static_cast<uint64_t>(folded.integer);
        }
    }
    /* a null pointer: zero bits, as the walker's null pointer constant */
    if (r.kind == Type::Kind::Pointer)
        return constant && !n.value && size == 8;
    bool scalar = r.kind == Type::Kind::Enumeration;
    if (r.kind == Type::Kind::Fundamental) {
        scalar = fundamental_type_is_integral(r.fundamental);
        /* a float's bits as the target stores it, a double's as held */
        if (r.fundamental == FundamentalType::Float) {
            scalar = true;
            value = float_storage_bits(value);
        } else if (r.fundamental == FundamentalType::Double) {
            scalar = true;
        } else if (r.fundamental == FundamentalType::Float16) {
            /* the 16 bits themselves, as a half-precision value stores them */
            scalar = true;
            value = half_storage_bits(value);
        } else if (r.fundamental == FundamentalType::Bfloat16) {
            scalar = true;
            value = float_storage_bits(value) >> 16;
        }
    }
    /* a long double of the target's 128-bit kinds: x87's ten bytes (x86-64) or
       binary128, from the double the analysis holds; one as wide as a double
       (Apple, MinGW) is that double */
    if (r.kind == Type::Kind::Fundamental &&
        (r.fundamental == FundamentalType::LongDouble ||
         r.fundamental == FundamentalType::Float128)) {
        if (size == 8 && r.fundamental == FundamentalType::LongDouble) {
            scalar = true;
        } else if (size == 16) {
            auto d = std::bit_cast<double>(value);
            common::F128U q = common::softfloat_of_double(d);
            if (common::softfloat_is_nan(q))
                return false;
            if (x86_64 && r.fundamental == FundamentalType::LongDouble) {
                std::array<uint8_t, 10> x87{};
                common::softfloat_to_x87(q, x87.data());
                for (uint32_t i = 0; i < 10; i++)
                    bytes[base + i] = x87[i];
            } else {
                for (uint32_t i = 0; i < 16; i++)
                    bytes[base + i] = static_cast<uint8_t>(q >> (8 * i));
            }
            return true;
        }
    }
    if (!scalar || (size != 1 && size != 2 && size != 4 && size != 8))
        return false;
    for (uint64_t i = 0; i < size; i++)
        bytes[base + i] = static_cast<uint8_t>(value >> (8 * i));
    return true;
}

/* a bit-field's constant, its width in bits written at the field's bit
   offset in the class at byte `base` (the bytes are zero already) */
bool ConstantData::bit_field(SemanticIndex index, const Entity &m,
                             uint64_t base, OwnedArray<uint8_t> &bytes) const
{
    const SemanticNode &n = node(index);
    const Type &r = analysis.type_table[m.type.unqualified()];
    bool integral = r.kind == Type::Kind::Enumeration ||
                    (r.kind == Type::Kind::Fundamental &&
                     fundamental_type_is_integral(r.fundamental));
    uint64_t width = m.details().bit_width;
    uint64_t at = base * 8 + m.details().bit_offset;
    if (!integral || !width || width > 64 ||
        (at + width + 7) / 8 > bytes.size())
        return false;
    uint64_t value = n.value;
    if (n.kind != SemanticNode::Kind::Constant ||
        n.evaluation != Constness::Constant) {
        /* an expression the analysis evaluates (a conversion, an operator) */
        if (n.kind == SemanticNode::Kind::Constant ||
            !evaluator.integer_constant(index, value, manifest))
            return false;
    }
    for (uint64_t i = 0; i < width; i++)
        if ((value >> i) & 1)
            bytes[(at + i) / 8] |= static_cast<uint8_t>(1u << ((at + i) % 8));
    return true;
}

/*
 * [abi:data-member-pointers]: "A data member pointer is represented as the
 * data member's offset in bytes from the address point of an object of the
 * base type", null as -1; [abi:member-function-pointers]: {ptr, adj}, ptr the
 * function's address, or a virtual one's v-table offset plus one (ARM:
 * the offset, the virtual flag in adj's low bit), a null one zero.
 */
bool ConstantData::member_pointer_bytes(
    SemanticIndex index, QualifiedType object, uint64_t base,
    OwnedArray<uint8_t> &bytes,
    OwnedArray<RawObjectRelocation> &relocations) const
{
    EntityIndex member;
    int64_t adjustment = 0;
    if (!member_pointer_value(index, member, adjustment))
        return false;
    uint64_t size = analysis.size_of_type(object);
    auto store = [&](uint64_t at, uint64_t width, uint64_t value) {
        for (uint64_t i = 0; i < width; i++)
            bytes[base + at + i] = static_cast<uint8_t>(value >> (8 * i));
    };
    if (record(record(object).operand).kind != Type::Kind::Function) {
        int64_t value = -1;
        if (member)
            value = static_cast<int64_t>(analysis.member_pointer_offset(
                        analysis.field_of(member))) +
                    adjustment;
        if (size != 4 && size != 8)
            return false;
        store(0, size, static_cast<uint64_t>(value));
        return true;
    }
    if (!member)
        return true;
    uint64_t pointer = analysis.pointer_size();
    const Entity &f = analysis.entity_table[member];
    /* [msvc.layout.memptr] one base at most: the function's address alone;
       more: and the this adjustment.  A virtual function's is its vcall
       thunk */
    if (microsoft && (size == pointer || size == 2 * pointer)) {
        if (size == pointer && adjustment)
            return false;
        auto kind = RawObjectTarget::Kind::Function;
        if (f.virtual_)
            kind = RawObjectTarget::Kind::VcallThunk;
        relocations.append(
            {.offset = static_cast<uint32_t>(base),
             .target = {.kind = kind, .entity = member, .at = node(index).at},
             .addend = 0,
             .size = static_cast<uint8_t>(pointer)});
        if (size == 2 * pointer)
            store(pointer, pointer, static_cast<uint64_t>(adjustment));
        return true;
    }
    if (size != 2 * pointer)
        return false;
    /* [abi:member-function-pointers]: the virtual flag is in ptr (the vtable
       offset plus one); on arm64 in the low bit of adj, as 32-bit ARM */
    int adj_shift = 1;
    if (x86_64)
        adj_shift = 0;
    int64_t adj = adjustment * (1 << adj_shift);
    if (f.virtual_) {
        store(0, pointer,
              static_cast<uint64_t>(
                  static_cast<int64_t>(f.details().vtable_slot) *
                      static_cast<int64_t>(pointer) +
                  (1 - adj_shift)));
        adj |= adj_shift;
    } else {
        relocations.append({.offset = static_cast<uint32_t>(base),
                            .target = {.kind = RawObjectTarget::Kind::Function,
                                       .entity = member,
                                       .at = node(index).at},
                            .addend = 0,
                            .size = static_cast<uint8_t>(pointer)});
    }
    store(pointer, pointer, static_cast<uint64_t>(adj));
    return true;
}

/* the static object a pointer expression or a glvalue designates and the
   offset in it ([expr.const]/11): a relocation, or for a null pointer or an
   integer cast to a pointer those bits; false for anything else */
bool ConstantData::address_bytes(SemanticIndex index, uint64_t base,
                                 OwnedArray<uint8_t> &bytes,
                                 OwnedArray<RawObjectRelocation> &relocations)
{
    using Target = RawObjectTarget::Kind;
    TokenIndex at = node(index).at;
    SemanticIndex place = index;
    int64_t addend = 0;
    int reference_hops = 0;
    auto relocation = [&](Target kind, EntityIndex entity,
                          SemanticIndex literal) {
        relocations.append({.offset = static_cast<uint32_t>(base),
                            .target = {.kind = kind,
                                       .entity = entity,
                                       .literal = literal,
                                       .at = at},
                            .addend = addend,
                            .size = 8});
        return true;
    };
    for (;;) {
        const SemanticNode &x = node(place);
        switch (x.kind) {
        case SemanticNode::Kind::LabelAddress:
            return relocation(Target::Label, {}, place);
        /* [ext:clang_source_location] the address of its static object */
        case SemanticNode::Kind::SourceLocation:
            return relocation(Target::SourceLocation, {}, place);
        case SemanticNode::Kind::StringLiteral:
            return relocation(Target::StringLiteral, {}, place);
        case SemanticNode::Kind::Address:
            place = x.as<SemanticNode::Kind::Address>().operand();
            if (!is_glvalue(node(place)))
                return false;
            continue;
        case SemanticNode::Kind::Indirection:
            place = x.as<SemanticNode::Kind::Indirection>().operand();
            continue;
        case SemanticNode::Kind::BindReference:
            place = x.as<SemanticNode::Kind::BindReference>().operand();
            if (!is_glvalue(node(place)))
                return false;
            continue;
        case SemanticNode::Kind::Entity: {
            EntityIndex e = x.entity_a();
            const Entity &v = analysis.entity_table[e];
            if (v.kind == Entity::Kind::Function)
                return relocation(Target::Address, e, {});
            if (v.kind != Entity::Kind::Variable || v.c11_thread_local ||
                v.cxx_thread_local || v.nonstatic_member)
                return false;
            Type::Kind k = record(v.type).kind;
            if (k != Type::Kind::LvalueReference &&
                k != Type::Kind::RvalueReference)
                return !v.automatic && relocation(Target::Address, e, {});
            /* [class.temporary]/6: a static reference extends its
               temporary, of static storage duration: that object's address */
            if (!v.definition)
                return false;
            if (!v.automatic && constant_extended_temporary(e))
                return relocation(Target::ExtendedTemporary, e, {});
            /* else the address of the object it is bound to */
            if (node(v.definition).kind != SemanticNode::Kind::BindReference ||
                ++reference_hops >= 8)
                return false;
            place = v.definition;
            continue;
        }
        case SemanticNode::Kind::Member: {
            EntityIndex member = x.as<SemanticNode::Kind::Member>().member();
            const Entity &m = analysis.entity_table[member];
            if (m.bit_field || m.virtual_base ||
                (!m.base_subobject &&
                 !analysis.initializer_member(analysis.field_of(member))))
                return false;
            addend += static_cast<int64_t>(m.details().offset);
            place = x.as<SemanticNode::Kind::Member>().object();
            continue;
        }
        /* __real / __imag of a complex object: its first or second half */
        case SemanticNode::Kind::ComplexPart: {
            auto part = x.as<SemanticNode::Kind::ComplexPart>();
            if (part.part() > 1)
                return false;
            addend += static_cast<int64_t>(part.part() *
                                           analysis.size_of_type(x.type));
            place = part.operand();
            continue;
        }
        /* [expr.add]/4, [expr.sub]: moved by whole elements */
        case SemanticNode::Kind::Subscript:
        case SemanticNode::Kind::Binary: {
            SemanticIndex pointer = x.children()[0];
            SemanticIndex count = x.children()[1];
            QualifiedType element = x.type;
            bool minus = false;
            if (x.kind == SemanticNode::Kind::Binary) {
                minus = x.operator_token() == PreprocessingOpOrPunc::Minus;
                if (record(x.type).kind != Type::Kind::Pointer ||
                    (!minus &&
                     x.operator_token() != PreprocessingOpOrPunc::Plus))
                    return false;
                element = record(x.type).operand;
            }
            if (record(node(pointer).type).kind != Type::Kind::Pointer)
                std::swap(pointer, count);
            uint64_t moved = 0;
            if (!evaluator.integer_constant(count, moved, manifest))
                return false;
            moved *= analysis.size_of_type(element);
            if (minus)
                moved = -moved;
            addend += static_cast<int64_t>(moved);
            place = pointer;
            continue;
        }
        /* [expr.cond]/4: a constant condition's chosen operand */
        case SemanticNode::Kind::Conditional: {
            auto chosen = x.as<SemanticNode::Kind::Conditional>();
            uint64_t condition = 0;
            if (!evaluator.integer_constant(chosen.condition(), condition,
                                            manifest))
                return false;
            place = chosen.when_false();
            if (condition)
                place = chosen.when_true();
            continue;
        }
        case SemanticNode::Kind::Conversion:
            break;
        default:
            return false;
        }
        SemanticIndex of = x.as<SemanticNode::Kind::Conversion>().operand();
        switch (x.conversion()) {
        /* [conv.ptr]/1: a null pointer constant is zero bits;
           [expr.reinterpret.cast]/5: an integer as a pointer's */
        case ConversionKind::NullPointer:
        case ConversionKind::IntegralToPointer: {
            uint64_t bits = 0;
            if (x.conversion() == ConversionKind::IntegralToPointer) {
                /* (no constant expression, [expr.const]/5.15) */
                if (!evaluator.integer_constant(of, bits, manifest))
                    return false;
            } else if (node(of).evaluation != Constness::Constant) {
                /* a call's effects happen when the program runs */
                return false;
            }
            bits += static_cast<uint64_t>(addend);
            for (uint64_t i = 0; i < 8; i++)
                bytes[base + i] = static_cast<uint8_t>(bits >> (8 * i));
            return true;
        }
        /* [conv.ptr]/3: the base subobject's address, a fixed offset in the
           derived object unless the base is virtual */
        case ConversionKind::BaseToDerived:
        case ConversionKind::DerivedToBase: {
            const Entity &sub =
                analysis.entity_table[x.as<SemanticNode::Kind::Conversion>()
                                          .base_subobject()];
            if (sub.virtual_base)
                return false;
            auto offset = static_cast<int64_t>(sub.details().offset);
            if (x.conversion() == ConversionKind::BaseToDerived)
                offset = -offset;
            addend += offset;
            break;
        }
        case ConversionKind::ArrayToPointer:
        case ConversionKind::FunctionToPointer:
        case ConversionKind::Pointer:
        case ConversionKind::QualificationCast:
        case ConversionKind::PointerCast:
            break;
        default:
            return false;
        }
        place = of;
    }
}

/* [abi:data-member-pointers]: the null data member pointer is -1, so an
   aggregate's members that nothing initializes are not zero bits: -1 is
   written at each of its data member pointers first, the initializer
   overwrites.  False for a union holding one (which member is null depends
   on the active one) */
bool ConstantData::null_member_pointers(QualifiedType t, uint64_t base,
                                        OwnedArray<uint8_t> &bytes) const
{
    const struct Type &r = record(t);
    if (!analysis.holds_data_member_pointer(t))
        return true;
    if (r.kind == Type::Kind::PointerToMember) {
        uint64_t size = analysis.size_of_type(t);
        if ((size != 4 && size != 8) || base + size > bytes.size())
            return false;
        for (uint64_t i = 0; i < size; i++)
            bytes[base + i] = 0xff;
        return true;
    }
    if (r.kind == Type::Kind::Array) {
        uint64_t stride = analysis.size_of_type(r.operand);
        if (!stride || !r.bound_known)
            return false;
        for (uint64_t i = 0; i < r.bound; i++)
            if (!null_member_pointers(r.operand, base + i * stride, bytes))
                return false;
        return true;
    }
    if (r.kind != Type::Kind::ClassType)
        return false;
    const Entity &x = analysis.entity_table[r.entity];
    if (x.details().virtual_base_count)
        return false;
    const sema::Class walked_class = analysis.class_of(r.entity);
    for (sema::Field member : walked_class.members()) {
        const Entity &m = analysis.entity_table[member];
        if (m.bit_field)
            continue;
        if (!null_member_pointers(m.type, base + m.details().offset, bytes))
            return false;
        /* a union is value-initialized as its first member (an initializer
           of another one starts from zero bytes, bytes_of) */
        if (x.union_)
            break;
    }
    return true;
}

bool ConstantData::null_object(QualifiedType object, RawObject &out) const
{
    uint64_t size = analysis.size_of_type(object);
    if (size > (1u << 30))
        return false;
    out.bytes.resize(size);
    for (uint8_t &b : out.bytes)
        b = 0;
    return null_member_pointers(object, 0, out.bytes);
}

bool ConstantData::as_written(QualifiedType object, SemanticIndex definition,
                              RawObject &out)
{
    if (reference_type(object)) {
        out.bytes.resize(analysis.pointer_size());
        for (uint8_t &b : out.bytes)
            b = 0;
        return address_bytes(definition, 0, out.bytes, out.relocations);
    }
    if (!null_object(object, out) ||
        !bytes_of(definition, object, 0, {}, 0, out.bytes, out.relocations))
        return false;
    if (out.bytes.size() > 4096) {
        /* all zero bits: the symbol holds no bytes (.bss) */
        out.zero = out.relocations.empty();
        for (const uint8_t &b : out.bytes)
            if (b)
                out.zero = false;
    }
    return true;
}

ConstantData::Verdict ConstantData::built(QualifiedType object,
                                          SemanticIndex definition,
                                          EntityIndex variable, RawObject &out)
{
    /* [impl.clang] before C++11 there is no constexpr: the implicitly
       declared constructor of a class that needs one (a virtual function)
       is code */
    if (before_cxx11 &&
        analysis.type_table[object.unqualified()].kind ==
            Type::Kind::ClassType &&
        !analysis.trivial_default_constructor(analysis.class_of(
            analysis.type_table[object.unqualified()].entity)))
        return Verdict::RunTime;
    const Entity &of = analysis.entity_table[variable];
    ScopedValue<bool> thread(per_thread,
                             of.c11_thread_local || of.cxx_thread_local);
    const bool outer_asked = evaluator.asked_constant_evaluated();
    evaluator.asked_constant_evaluated() = false;
    const bool outer_mode = manifest;
    manifest = true;
    const bool written = as_written(object, definition, out);
    manifest = outer_mode;
    const bool asked = evaluator.asked_constant_evaluated();
    evaluator.asked_constant_evaluated() = outer_asked;
    if (written && !asked)
        return Verdict::AsWritten;
    SemanticIndex tree;
    const Constness constant = evaluator.constant_tree(
        object, definition, analysis.variable_of(variable), tree);
    evaluator.asked_constant_evaluated() = outer_asked;
    /* (a reference's referent is read again at run time: not AsWritten when
       it may be another one then) */
    if (written && constant == Constness::Constant)
        return Verdict::Evaluated;
    out = RawObject();
    if (written) {
        /* constant data, but no constant expression (a cast of an integer
           to a pointer): all of it is evaluated as at run time */
        manifest = false;
        const bool again = as_written(object, definition, out);
        manifest = outer_mode;
        if (again)
            return Verdict::Evaluated;
        out = RawObject();
        return Verdict::RunTime;
    }
    if (tree && constant == Constness::Constant &&
        as_written(object, tree, out))
        return Verdict::Evaluated;
    return Verdict::RunTime;
}

bool ConstantData::build(QualifiedType object, SemanticIndex definition,
                         EntityIndex variable, RawObject &out)
{
    if (definition != analysis.entity_table[variable].definition)
        return built(object, definition, variable, out) != Verdict::RunTime;
    const Verdict known = remembered(initializers, variable);
    /* (known: no reference member holds a thread's temporary) */
    if (known == Verdict::AsWritten)
        return as_written(object, definition, out);
    if (known != Verdict::RunTime)
        remembered(initializers, variable) =
            built(object, definition, variable, out);
    return remembered(initializers, variable) != Verdict::RunTime;
}

} // namespace cplusplus
