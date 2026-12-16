/* raw-object.cpp: a constant-initialized object as its bytes, from the analysis alone (raw-object.h) */
#include <algorithm>

#include "frontend/cplusplus/c-headers.h"
#include "frontend/cplusplus/raw-object.h"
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
 * with no C node (PLAN-cxx-emit.md U3).  Written at `base` in `bytes`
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

bool RawObjectBuilder::bytes_of(
    SemanticIndex index, QualifiedType object, uint64_t base,
    EntityIndex complete, uint64_t at, OwnedArray<uint8_t> &bytes,
    OwnedArray<RawObjectRelocation> &relocations) const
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
            return !analysis.dynamic_of(r.entity);
        return r.kind == Type::Kind::Fundamental ||
               r.kind == Type::Kind::Enumeration ||
               r.kind == Type::Kind::Pointer ||
               r.kind == Type::Kind::PointerToMember ||
               r.kind == Type::Kind::Array;
    }
    if (n.kind == SemanticNode::Kind::InitializerList) {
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
            if (element_count &&
                (!stride || (element.cv().has(cv_const) && !reads_folded)))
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
                analysis.dynamic_of(r.entity) || x.details().base_count)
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
                    if (analysis.initializer_member(
                            analysis.class_members[x.first_member + i]))
                        active = analysis.class_members[x.first_member + i];
            }
            if (!active)
                return false;
            const Entity &m = analysis.entity_table[active];
            /* (the active member's own null pointers to data members: the
               zeroing took the first member's) */
            return !m.bit_field &&
                   (reads_folded || !m.type.cv().has(cv_const)) &&
                   null_member_pointers(m.type, base, bytes) &&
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
        Optional<const DynamicClass &> dynamic = analysis.dynamic_of(r.entity);
        if (dynamic && !dynamic->primary_base) {
            if (analysis.entity_table[complete].details().virtual_base_count)
                return false;
            Optional<const DynamicClass &> whole =
                analysis.dynamic_of(complete);
            uint32_t group = 0;
            while (group < whole->group_count &&
                   analysis.vtable_groups[whole->first_group + group].offset !=
                       at)
                group++;
            if (group == whole->group_count)
                return false;
            TableSpec t;
            t.k = complete;
            t.layout = complete;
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
            if (!analysis.initializer_member(member))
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
        string_literal_data(analysis, n, data);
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
        SemanticIndex place = index;
        if (n.kind == SemanticNode::Kind::BindReference)
            place = n.as<SemanticNode::Kind::BindReference>().operand();
        return base + analysis.pointer_size() <= bytes.size() &&
               place_relocation(place, 0, base, n.at, relocations);
    }
    if (r.kind == Type::Kind::Pointer && size == 8 &&
        n.kind != SemanticNode::Kind::Constant)
        return address_bytes(index, base, bytes, relocations) ||
               evaluated_pointer(index, base, bytes, relocations);
    /* a 128-bit integer: all of its bits from the evaluator */
    if (size == 16 && integral_type(r)) {
        return evaluator.wide_integer_constant(index, &bytes[base]);
    }
    /* std::nullptr_t has one value: zero bits */
    if (r.kind == Type::Kind::Fundamental &&
        r.fundamental == FundamentalType::StdNullptrT)
        return size == 8;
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
            if (x87_long_double &&
                r.fundamental == FundamentalType::LongDouble) {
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
            if (address_bytes(address, base, bytes, relocations) ||
                evaluated_pointer(address, base, bytes, relocations))
                return true;
        }
        if (floating) {
            if (!evaluator.floating_constant(index, value))
                return false;
        } else if (!evaluator.integer_constant(index, value)) {
            return false;
        }
    }
    /* a null pointer: zero bits, as the walker's null pointer constant */
    if (r.kind == Type::Kind::Pointer ||
        (r.kind == Type::Kind::Fundamental &&
         r.fundamental == FundamentalType::StdNullptrT))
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
            if (x87_long_double &&
                r.fundamental == FundamentalType::LongDouble) {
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
bool RawObjectBuilder::bit_field(SemanticIndex index, const Entity &m,
                                 uint64_t base,
                                 OwnedArray<uint8_t> &bytes) const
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
            !evaluator.integer_constant(index, value))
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
bool RawObjectBuilder::member_pointer_bytes(
    SemanticIndex index, QualifiedType object, uint64_t base,
    OwnedArray<uint8_t> &bytes,
    OwnedArray<RawObjectRelocation> &relocations) const
{
    EntityIndex member;
    int64_t adjustment = 0;
    if (!constants.member_pointer_value(index, member, adjustment))
        return false;
    uint64_t size = analysis.size_of_type(object);
    auto store = [&](uint64_t at, uint64_t width, uint64_t value) {
        for (uint64_t i = 0; i < width; i++)
            bytes[base + at + i] = static_cast<uint8_t>(value >> (8 * i));
    };
    if (record(record(object).operand).kind != Type::Kind::Function) {
        int64_t value = -1;
        if (member)
            value =
                static_cast<int64_t>(analysis.member_pointer_offset(member)) +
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

/* a pointer expression as the place it points into and the bytes added to
   it ([expr.add]/4's whole elements, a base subobject's offset); a null
   pointer or an integer cast to a pointer has no place: `integer`, its bits */
bool RawObjectBuilder::peel_address(SemanticIndex index, SemanticIndex &place,
                                    int64_t &pointer_addend, bool &integer,
                                    uint64_t &bits) const
{
    integer = false;
    place = index;
    pointer_addend = 0;
    for (;;) {
        const SemanticNode &x = node(place);
        if (x.kind == SemanticNode::Kind::Address) {
            place = x.as<SemanticNode::Kind::Address>().operand();
            break;
        }
        /* [ext:clang_source_location] the address of its static object */
        if (x.kind == SemanticNode::Kind::SourceLocation ||
            x.kind == SemanticNode::Kind::LabelAddress)
            break;
        if (x.kind == SemanticNode::Kind::Binary &&
            record(x.type).kind == Type::Kind::Pointer &&
            (x.operator_token() == PreprocessingOpOrPunc::Plus ||
             x.operator_token() == PreprocessingOpOrPunc::Minus)) {
            /* [expr.add]/4: the pointer moved by whole elements */
            SemanticIndex left = x.as<SemanticNode::Kind::Binary>().left();
            SemanticIndex right = x.as<SemanticNode::Kind::Binary>().right();
            bool minus = x.operator_token() == PreprocessingOpOrPunc::Minus;
            if (record(node(left).type).kind != Type::Kind::Pointer) {
                if (minus)
                    return false;
                std::swap(left, right);
            }
            uint64_t count = 0;
            if (!evaluator.integer_constant(right, count))
                return false;
            int64_t step = static_cast<int64_t>(count) *
                           static_cast<int64_t>(
                               analysis.size_of_type(record(x.type).operand));
            if (minus)
                step = -step;
            pointer_addend += step;
            place = left;
            continue;
        }
        if (x.kind != SemanticNode::Kind::Conversion)
            return false;
        auto kind = x.conversion();
        /* [conv.ptr]/1: a null pointer constant is zero bits */
        if (kind == ConversionKind::NullPointer && place == index) {
            integer = true;
            bits = 0;
            return true;
        }
        if (kind == ConversionKind::ArrayToPointer ||
            kind == ConversionKind::FunctionToPointer) {
            place = x.as<SemanticNode::Kind::Conversion>().operand();
            break;
        }
        /* [expr.reinterpret.cast]/5: an integer as a pointer's bits */
        if (kind == ConversionKind::IntegralToPointer) {
            bits = 0;
            if (!evaluator.integer_constant(
                    x.as<SemanticNode::Kind::Conversion>().operand(), bits))
                return false;
            integer = true;
            bits += static_cast<uint64_t>(pointer_addend);
            return true;
        }
        /* [conv.ptr]/3: the base subobject's address, a fixed offset in the
           derived object unless the base is virtual */
        if (kind == ConversionKind::BaseToDerived) {
            const Entity &sub =
                analysis.entity_table[x.as<SemanticNode::Kind::Conversion>()
                                          .base_subobject()];
            if (sub.virtual_base)
                return false;
            pointer_addend -= static_cast<int64_t>(sub.details().offset);
            place = x.as<SemanticNode::Kind::Conversion>().operand();
            continue;
        }
        if (kind == ConversionKind::DerivedToBase) {
            const Entity &sub =
                analysis.entity_table[x.as<SemanticNode::Kind::Conversion>()
                                          .base_subobject()];
            if (sub.virtual_base)
                return false;
            pointer_addend += static_cast<int64_t>(sub.details().offset);
            place = x.as<SemanticNode::Kind::Conversion>().operand();
            continue;
        }
        if (kind != ConversionKind::Pointer &&
            kind != ConversionKind::QualificationCast &&
            kind != ConversionKind::PointerCast)
            return false;
        place = x.as<SemanticNode::Kind::Conversion>().operand();
    }
    return true;
}

/* the address of a static object, a place in one or a sum of those: a
   relocation against its symbol (the walker's address constants) */
bool RawObjectBuilder::address_bytes(
    SemanticIndex index, uint64_t base, OwnedArray<uint8_t> &bytes,
    OwnedArray<RawObjectRelocation> &relocations) const
{
    SemanticIndex place;
    int64_t pointer_addend = 0;
    bool integer = false;
    uint64_t bits = 0;
    if (!peel_address(index, place, pointer_addend, integer, bits))
        return false;
    if (integer) {
        for (uint64_t i = 0; i < 8; i++)
            bytes[base + i] = static_cast<uint8_t>(bits >> (8 * i));
        return true;
    }
    return place_relocation(place, pointer_addend, base, node(index).at,
                            relocations);
}

/* an address or integer the analysis evaluates (offsetof's idiom, a cast of
   an address) */
bool RawObjectBuilder::evaluated_pointer(
    SemanticIndex index, uint64_t base, OwnedArray<uint8_t> &bytes,
    OwnedArray<RawObjectRelocation> &relocations) const
{
    const SemanticNode &n = node(index);
    /* what the analysis evaluates to an address in an object or to an
       integer (offsetof's idiom, a cast of an address) */
    EntityIndex entity;
    int64_t offset = 0;
    if (!evaluator.pointer_constant(index, entity, offset))
        return false;
    if (!entity) {
        for (uint64_t i = 0; i < 8; i++)
            bytes[base + i] =
                static_cast<uint8_t>(static_cast<uint64_t>(offset) >> (8 * i));
        return true;
    }
    const Entity &e = analysis.entity_table[entity];
    Type::Kind ek = record(e.type).kind;
    if (e.c11_thread_local || e.cxx_thread_local ||
        ek == Type::Kind::LvalueReference ||
        ek == Type::Kind::RvalueReference ||
        (e.kind != Entity::Kind::Variable && e.kind != Entity::Kind::Function))
        return false;
    relocations.append({.offset = static_cast<uint32_t>(base),
                        .target = {.kind = RawObjectTarget::Kind::Address,
                                   .entity = entity,
                                   .at = n.at},
                        .addend = offset,
                        .size = 8});
    return true;
}

/* the relocation to the static object `place` names (an entity, a string
   literal, a member or element of one, through reference variables bound to
   a static object), `addend` bytes in: false for anything else */
bool RawObjectBuilder::place_relocation(
    SemanticIndex place, int64_t addend, uint64_t base, TokenIndex at,
    OwnedArray<RawObjectRelocation> &relocations) const
{
    if (node(place).kind == SemanticNode::Kind::LabelAddress) {
        relocations.append({.offset = static_cast<uint32_t>(base),
                            .target = {.kind = RawObjectTarget::Kind::Label,
                                       .literal = place,
                                       .at = at},
                            .addend = addend,
                            .size = 8});
        return true;
    }
    if (node(place).kind == SemanticNode::Kind::SourceLocation) {
        relocations.append(
            {.offset = static_cast<uint32_t>(base),
             .target = {.kind = RawObjectTarget::Kind::SourceLocation,
                        .literal = place,
                        .at = at},
             .addend = addend,
             .size = 8});
        return true;
    }
    if (!constants.static_lvalue(place))
        return false;
    /* &s.m, &a[2]: the object's relocation and the offset in it */
    int reference_hops = 0;
    for (;;) {
        const SemanticNode &x = node(place);
        if (x.kind == SemanticNode::Kind::Entity) {
            /* &r of a reference variable bound to a static object: the
               address of that object */
            const Entity &v = analysis.entity_table[x.entity_a()];
            Type::Kind k = record(v.type).kind;
            /* [class.temporary]/6: a static reference extends its temporary,
               of static storage duration: that object's address */
            if ((k == Type::Kind::LvalueReference ||
                 k == Type::Kind::RvalueReference) &&
                v.kind == Entity::Kind::Variable && v.definition &&
                !v.c11_thread_local && !v.cxx_thread_local && !v.automatic &&
                constants.constant_extended_temporary(v.definition)) {
                relocations.append(
                    {.offset = static_cast<uint32_t>(base),
                     .target = {.kind =
                                    RawObjectTarget::Kind::ExtendedTemporary,
                                .entity = x.entity_a(),
                                .at = at},
                     .addend = addend,
                     .size = 8});
                return true;
            }
            if ((k == Type::Kind::LvalueReference ||
                 k == Type::Kind::RvalueReference) &&
                v.kind == Entity::Kind::Variable && v.definition &&
                node(v.definition).kind == SemanticNode::Kind::BindReference &&
                !v.c11_thread_local && !v.cxx_thread_local &&
                ++reference_hops < 8) {
                place = node(v.definition)
                            .as<SemanticNode::Kind::BindReference>()
                            .operand();
                if (!constants.static_lvalue(place))
                    return false;
                continue;
            }
            break;
        }
        if (x.kind == SemanticNode::Kind::StringLiteral)
            break;
        if (x.kind == SemanticNode::Kind::Member) {
            EntityIndex member = x.as<SemanticNode::Kind::Member>().member();
            const Entity &m = analysis.entity_table[member];
            if (m.bit_field || m.virtual_base ||
                (!m.base_subobject && !analysis.initializer_member(member)))
                return false;
            addend += static_cast<int64_t>(m.details().offset);
            place = x.as<SemanticNode::Kind::Member>().object();
            continue;
        }
        /* __real / __imag of a complex object: its first or second half */
        if (x.kind == SemanticNode::Kind::ComplexPart) {
            if (x.as<SemanticNode::Kind::ComplexPart>().part() > 1)
                return false;
            if (x.as<SemanticNode::Kind::ComplexPart>().part() == 1)
                addend += static_cast<int64_t>(analysis.size_of_type(x.type));
            place = x.as<SemanticNode::Kind::ComplexPart>().operand();
            continue;
        }
        /* a derived object as its base subobject, or back: a fixed offset */
        if (x.kind == SemanticNode::Kind::Conversion &&
            (x.conversion() == ConversionKind::DerivedToBase ||
             x.conversion() == ConversionKind::BaseToDerived)) {
            const Entity &sub =
                analysis.entity_table[x.as<SemanticNode::Kind::Conversion>()
                                          .base_subobject()];
            if (sub.virtual_base)
                return false;
            if (x.conversion() == ConversionKind::DerivedToBase)
                addend += static_cast<int64_t>(sub.details().offset);
            else
                addend -= static_cast<int64_t>(sub.details().offset);
            place = x.as<SemanticNode::Kind::Conversion>().operand();
            continue;
        }
        /* *p of a pointer the evaluator's tree names: the place p points
           into */
        if (x.kind == SemanticNode::Kind::Indirection) {
            SemanticIndex inner;
            int64_t moved = 0;
            bool integer = false;
            uint64_t bits = 0;
            if (!peel_address(x.as<SemanticNode::Kind::Indirection>().operand(),
                              inner, moved, integer, bits) ||
                integer)
                return false;
            addend += moved;
            place = inner;
            continue;
        }
        if (x.kind != SemanticNode::Kind::Subscript)
            return false;
        SemanticIndex array = x.as<SemanticNode::Kind::Subscript>().base();
        SemanticIndex element = x.as<SemanticNode::Kind::Subscript>().index();
        if (x.as<SemanticNode::Kind::Subscript>().index_first())
            std::swap(array, element);
        const SemanticNode &a = node(array);
        uint64_t position = 0;
        if (a.kind != SemanticNode::Kind::Conversion ||
            a.conversion() != ConversionKind::ArrayToPointer ||
            !evaluator.integer_constant(element, position))
            return false;
        addend += static_cast<int64_t>(position) *
                  static_cast<int64_t>(analysis.size_of_type(x.type));
        place = a.as<SemanticNode::Kind::Conversion>().operand();
    }
    const SemanticNode &target = node(place);
    if (target.kind == SemanticNode::Kind::StringLiteral) {
        relocations.append(
            {.offset = static_cast<uint32_t>(base),
             .target = {.kind = RawObjectTarget::Kind::StringLiteral,
                        .literal = place,
                        .at = at},
             .addend = addend,
             .size = 8});
        return true;
    }
    const Entity &e = analysis.entity_table[target.entity_a()];
    /* (a reference's symbol is not the address of its object) */
    if (analysis.type_table[e.type.unqualified()].kind ==
            Type::Kind::LvalueReference ||
        analysis.type_table[e.type.unqualified()].kind ==
            Type::Kind::RvalueReference)
        return false;
    if (e.c11_thread_local || e.cxx_thread_local ||
        (e.kind != Entity::Kind::Variable && e.kind != Entity::Kind::Function))
        return false;
    relocations.append({.offset = static_cast<uint32_t>(base),
                        .target = {.kind = RawObjectTarget::Kind::Address,
                                   .entity = target.entity_a(),
                                   .at = at},
                        .addend = addend,
                        .size = 8});
    return true;
}

/* [dcl.init.ref]: a reference bound to a variable or function of static
   storage duration is that object's address, a pointer's bytes */
bool RawObjectBuilder::reference_to_object(SemanticIndex definition,
                                           RawObject &out) const
{
    if (node(definition).kind == SemanticNode::Kind::BindReference)
        definition =
            node(definition).as<SemanticNode::Kind::BindReference>().operand();
    out.bytes.resize(analysis.pointer_size());
    for (uint8_t &b : out.bytes)
        b = 0;
    return place_relocation(definition, 0, 0, node(definition).at,
                            out.relocations);
}

/* [abi:data-member-pointers]: the null data member pointer is -1, so an
   aggregate's members that nothing initializes are not zero bits: -1 is
   written at each of its data member pointers first, the initializer
   overwrites.  False for a union holding one (which member is null depends
   on the active one) */
bool RawObjectBuilder::null_member_pointers(QualifiedType t, uint64_t base,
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
    for (EntityIndex member : analysis.members_of(x)) {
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

bool RawObjectBuilder::null_object(QualifiedType object, RawObject &out) const
{
    uint64_t size = analysis.size_of_type(object);
    if (!size || size > (1u << 30))
        return false;
    out.bytes.resize(size);
    for (uint8_t &b : out.bytes)
        b = 0;
    return null_member_pointers(object, 0, out.bytes);
}

bool RawObjectBuilder::build(QualifiedType object, SemanticIndex definition,
                             bool folds_reads, RawObject &out) const
{
    reads_folded = folds_reads;
    Type::Kind kind = record(object).kind;
    if (kind == Type::Kind::LvalueReference ||
        kind == Type::Kind::RvalueReference)
        return reference_to_object(definition, out);
    if (!folds_reads && object.cv().has(cv_const) &&
        record(object).kind != Type::Kind::Array &&
        !analysis.is_class_type(object))
        return false;
    uint64_t size = analysis.size_of_type(object);
    if (size > (1u << 30))
        return false;
    out.bytes.resize(size);
    for (uint8_t &b : out.bytes)
        b = 0;
    if (!null_member_pointers(object, 0, out.bytes))
        return false;
    if (!bytes_of(definition, object, 0, {}, 0, out.bytes, out.relocations))
        return false;
    if (size > 4096) {
        /* all zero bits: the symbol holds no bytes (.bss) */
        out.zero = out.relocations.empty();
        for (const uint8_t &b : out.bytes)
            if (b)
                out.zero = false;
    }
    return true;
}

} // namespace cplusplus
