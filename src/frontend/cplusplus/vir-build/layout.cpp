/* layout: part of the emitter of one function (function-internal.h) */
#include "function-internal.h"

namespace cplusplus::codegen::virbuild
{

bool Emitter::data_member_pointer(QualifiedType t) const
{
    const Type &k = record(t);
    return k.kind == Type::Kind::PointerToMember &&
           record(k.operand).kind != Type::Kind::Function;
}

/* [abi:data-member-pointers] where the pointers to data members of an object
   of type t at offset base are: each is null (-1), not zero bytes.  False for
   a class with virtual bases */
bool Emitter::null_member_pointers(QualifiedType t, uint64_t base,
                                   OwnedArray<NullMemberPointer> &offsets) const
{
    if (!a.holds_data_member_pointer(t))
        return true;
    const Type &k = record(t);
    if (k.kind == Type::Kind::Array) {
        uint64_t element = a.size_of_type(k.operand);
        uint64_t count = 0;
        if (element)
            count = a.size_of_type(t) / element;
        for (uint64_t i = 0; i < count; i++)
            if (!null_member_pointers(k.operand, base + i * element, offsets))
                return false;
        return true;
    }
    if (data_member_pointer(t)) {
        uint64_t size = a.size_of_type(t);
        if (size != 4 && size != 8)
            return false;
        offsets.append({.offset = base, .size = size});
        return true;
    }
    if (k.kind != Type::Kind::ClassType)
        return false;
    const Entity &c = a.entity_table[k.entity];
    /* (a union's members overlap: only its first is active, and a -1 would be written over it) */
    if (c.details().virtual_base_count || c.union_)
        return false;
    const sema::Class walked_class = a.class_of(k.entity);
    for (sema::Base bi : walked_class.bases()) {
        const Entity &base_class = a.entity_table[bi];
        if (!null_member_pointers(base_class.type,
                                  base + base_class.details().offset, offsets))
            return false;
    }
    const sema::Class walked_class_2 = a.class_of(k.entity);
    for (sema::Field m : walked_class_2.members()) {
        const Entity &member = a.entity_table[m];
        if (member.base_subobject)
            continue;
        if (!null_member_pointers(member.type, base + member.details().offset,
                                  offsets))
            return false;
    }
    return true;
}

bool Emitter::member_function_pointer(QualifiedType t) const
{
    const Type &k = record(t);
    return k.kind == Type::Kind::PointerToMember &&
           record(k.operand).kind == Type::Kind::Function;
}

bool Emitter::in_memory(QualifiedType t) const
{
    return record(t).kind == Type::Kind::ClassType ||
           member_function_pointer(t) || vector(t) || wide(t) ||
           va_list_record(t) || complex(t) || bool_vector(t) ||
           half_vector(t) || volatile_wide(t);
}

/* [ext:clang_ext_vector_type] packed bits, here up to 64 lanes */
bool Emitter::bool_vector(QualifiedType t) const
{
    const Type &k = record(t);
    Scalar element = Scalar::I64;
    return is_vector_kind(k.kind) && !t.cv().has(cv_volatile) &&
           scalar_of(k.operand, element) && element == Scalar::Bool &&
           k.bound <= 64;
}

/* a vector of halves: no operations on its lanes, only its bytes */
bool Emitter::half_vector(QualifiedType t) const
{
    const Type &k = record(t);
    if (!is_vector_kind(k.kind) || t.cv().has(cv_volatile))
        return false;
    Wide element = wide_kind(k.operand);
    return element == Wide::Half || element == Wide::Bfloat;
}

QualifiedType unqualified(QualifiedType t)
{
    return QualifiedType::make(t.unqualified(), Qualifiers::from_raw(0));
}

bool Emitter::volatile_wide(QualifiedType t) const
{
    /* (a volatile vector is its bytes in memory too, no SSA value) */
    return t.cv().has(cv_volatile) &&
           (wide_kind(unqualified(t)) != Wide::None ||
            is_vector_kind(record(t).kind));
}

/* each word accessed once, as volatile ([dcl.type.cv]/5) */
void Emitter::volatile_copy(const Address &to, const Address &from,
                            uint64_t size)
{
    /* (the widest word the size is a multiple of: a 4-byte vector must not
       touch the member after it) */
    Scalar word = Scalar::U64;
    uint32_t bytes = 8;
    if (size % 8 != 0) {
        word = Scalar::U32;
        bytes = 4;
    }
    if (size % 4 != 0) {
        word = Scalar::U16;
        bytes = 2;
    }
    if (size % 2 != 0) {
        word = Scalar::U8;
        bytes = 1;
    }
    for (uint64_t at = 0; at < size; at += bytes) {
        auto offset = static_cast<int64_t>(at);
        Value v = b->load({.address = b->offset(from.at, offset),
                           .scalar = word,
                           .align = align_at(from.align, at),
                           .is_volatile = true});
        b->store({.address = b->offset(to.at, offset),
                  .scalar = word,
                  .align = align_at(to.align, at),
                  .is_volatile = true},
                 v);
    }
}

/* a class that is one half and nothing else: passed as the half */
bool Emitter::lone_half(QualifiedType t) const
{
    const Type &k = record(t);
    if (k.kind != Type::Kind::ClassType || a.size_of_type(t) != 2)
        return false;
    uint32_t members = 0;
    bool half = false;
    const sema::Class walked_class_3 = a.class_of(k.entity);
    for (sema::Field m : walked_class_3.members()) {
        const Entity &member = a.entity_table[m];
        if (member.kind != Entity::Kind::Variable || member.base_subobject)
            continue;
        members++;
        Wide w = wide_kind(member.type);
        half = w == Wide::Half || w == Wide::Bfloat || lone_half(member.type);
    }
    return members == 1 && half && a.class_of(k.entity).bases().empty();
}

/* AAPCS64 C.8: a member (not the class's own alignment-specifier) aligned
   to 16 starts the argument at an even register */
bool Emitter::needs_even_pair(QualifiedType t) const
{
    const Type &k = record(t);
    if (k.kind == Type::Kind::Array)
        return needs_even_pair(k.operand);
    if (k.kind != Type::Kind::ClassType)
        return false;
    const sema::Class walked_class_4 = a.class_of(k.entity);
    for (sema::Base bi : walked_class_4.bases())
        if (a.alignment_of_type(a.entity_table[bi].type) >= 16)
            return true;
    const sema::Class walked_class_5 = a.class_of(k.entity);
    for (sema::Field m : walked_class_5.members()) {
        const Entity &member = a.entity_table[m];
        if (member.kind != Entity::Kind::Variable || member.base_subobject)
            continue;
        if (member.details().alignment >= 16 ||
            a.alignment_of_type(member.type) >= 16)
            return true;
    }
    return false;
}

/* the initializer a read of object, a constexpr variable of internal
   linkage and a wide type, is made from, as clang folds it and drops the
   variable; 0: none */
SemanticIndex Emitter::folded_wide(SemanticIndex object) const
{
    const SemanticNode &n = node(object);
    if (n.kind != SemanticNode::Kind::Entity)
        return {};
    const Entity &x = a.entity_table[n.declared_a()];
    if (x.kind != Entity::Kind::Variable || x.automatic || !x.constexpr_ ||
        x.linkage_of_name == Entity::Linkage::External ||
        x.type.cv().has(cv_volatile) || !wide(unqualified(x.type)) ||
        !x.definition || node(x.definition).category != ValueCategory::Prvalue)
        return {};
    return x.definition;
}

bool Emitter::constexpr_member_read(SemanticIndex index) const
{
    while (node(index).kind == SemanticNode::Kind::Conversion)
        index = node(index).as<SemanticNode::Kind::Conversion>().operand();
    SemanticIndex base = index;
    while (node(base).kind == SemanticNode::Kind::Member)
        base = node(base).as<SemanticNode::Kind::Member>().object();
    if (base == index || node(base).kind != SemanticNode::Kind::Entity)
        return false;
    const Entity &x = a.entity_table[node(base).declared_a()];
    return x.kind == Entity::Kind::Variable && !x.automatic && x.constexpr_ &&
           !x.type.cv().has(cv_volatile);
}

bool Emitter::folded_comparison(SemanticIndex index, uint64_t &folded) const
{
    const SemanticNode &n = node(index);
    Scalar s = Scalar::I64;
    if (n.kind != SemanticNode::Kind::Binary || !scalar_of(n.type, s) ||
        ::codegen::gen::scalar_is_float(s) || s == Scalar::Ptr)
        return false;
    /* the branch replaces both operands: neither may do anything
       ([expr.comma]/1: `x.m == (++y, 1)` increments y) */
    auto inert = [&](SemanticIndex operand) {
        if (constexpr_member_read(operand))
            return true;
        while (node(operand).kind == SemanticNode::Kind::Conversion)
            operand =
                node(operand).as<SemanticNode::Kind::Conversion>().operand();
        const SemanticNode &o = node(operand);
        if (o.kind == SemanticNode::Kind::Constant)
            return true;
        if (o.kind != SemanticNode::Kind::Entity)
            return false;
        const Entity &x = a.entity_table[o.declared_a()];
        return x.kind == Entity::Kind::Enumerator ||
               (x.usable == Constness::Constant &&
                !x.type.cv().has(cv_volatile));
    };
    auto compared = n.as<SemanticNode::Kind::Binary>();
    return (constexpr_member_read(compared.left()) ||
            constexpr_member_read(compared.right())) &&
           inert(compared.left()) && inert(compared.right()) &&
           r.unit.integer_value(index, &folded);
}

bool Emitter::complex(QualifiedType t) const
{
    const Type &k = record(t);
    if (k.kind != Type::Kind::Complex || t.cv().has(cv_volatile))
        return false;
    Scalar part = Scalar::I64;
    /* (a long double part is a wide object of its own, in memory) */
    /* (a half's two bytes are no wide object's) */
    if (wide(k.operand) && !is_int128(wide_kind(k.operand)))
        return wide_kind(k.operand) != Wide::Half;
    return scalar_of(k.operand, part) &&
           (part == Scalar::F32 || part == Scalar::F64);
}

bool Emitter::atomic_of(QualifiedType t, Scalar &s) const
{
    const Type &k = record(t);
    return k.kind == Type::Kind::Atomic && scalar_of(k.operand, s);
}

/* [impl.clang] AAPCS64's va_list, a 32-byte structure (x86-64's is an array
   of one __va_list_tag; Apple's is a pointer, a scalar: scalar_of) */
bool Emitter::va_list_record(QualifiedType t) const
{
    const Type &k = record(t);
    return r.target == vir::Target::A64Linux &&
           k.kind == Type::Kind::Fundamental &&
           k.fundamental == FundamentalType::BuiltinVaList;
}

bool Emitter::wide(QualifiedType t) const
{
    Passing unused;
    return wide_passing(t, false, unused);
}

Wide Emitter::wide_kind(QualifiedType t) const
{
    const Type &k = record(t);
    if (k.kind != Type::Kind::Fundamental || t.cv().has(cv_volatile))
        return Wide::None;
    /* Windows x64 has the 128-bit integers (by the address of a copy); its
       long double is a double and no other wide float is built */
    if (r.windows) {
        if (k.fundamental == FundamentalType::Int128)
            return Wide::Signed128;
        if (k.fundamental == FundamentalType::UnsignedInt128)
            return Wide::Unsigned128;
        /* (a half in a floating register, as SysV's) */
        if (k.fundamental == FundamentalType::Float16)
            return Wide::Half;
        if (k.fundamental == FundamentalType::Bfloat16)
            return Wide::Bfloat;
        return Wide::None;
    }
    bool x64 = r.target == vir::Target::X8664linux;
    bool linux_target = x64 || r.target == vir::Target::A64Linux;
    if (!linux_target && r.target != vir::Target::A64Darwin)
        return Wide::None;
    switch (k.fundamental) {
    case FundamentalType::Int128:
        return Wide::Signed128;
    case FundamentalType::UnsignedInt128:
        return Wide::Unsigned128;
    case FundamentalType::Float128:
        if (linux_target)
            return Wide::Quad;
        return Wide::None;
    case FundamentalType::LongDouble:
        /* (Apple's is double's format: a scalar, scalar_of) */
        if (!linux_target || a.size_of_type(t) != 16)
            return Wide::None;
        if (x64)
            return Wide::X87;
        return Wide::Quad;
    case FundamentalType::Float16:
    case FundamentalType::Bfloat16:
        if (k.fundamental == FundamentalType::Float16)
            return Wide::Half;
        return Wide::Bfloat;
    default:
        return Wide::None;
    }
}

bool Emitter::wide_passing(QualifiedType t, bool result, Passing &out) const
{
    Wide w = wide_kind(t);
    if (w == Wide::None)
        return false;
    out = passing_of(w, r.target == vir::Target::X8664linux, result);
    out.exact_size = (w == Wide::Half || w == Wide::Bfloat) &&
                     r.target == vir::Target::A64Darwin;
    return true;
}

vir::Type Emitter::whole_vector(uint64_t bytes) const
{
    /* (without SSE2 there is no vector register to use) */
    if (r.target != vir::Target::X8664linux || !r.integer_vector_bytes ||
        bytes > r.vector_bytes)
        return vir::Type::Void;
    if (bytes == 16)
        return vir::Type::I64x2;
    if (bytes == 32)
        return vir::Type::I64x4;
    if (bytes == 64)
        return vir::Type::I64x8;
    return vir::Type::Void;
}

/* ... and with the integer instructions of its width: AVX2's, AVX-512BW's */
vir::Type Emitter::integer_vector(uint64_t bytes) const
{
    if (bytes > r.integer_vector_bytes)
        return vir::Type::Void;
    return whole_vector(bytes);
}

/* the longest memcpy of a constant size without a call: clang's eight moves
   of the widest register, for x86-64 */
uint64_t Emitter::inline_copy_limit() const
{
    if (r.target != vir::Target::X8664linux || !r.integer_vector_bytes)
        return 64;
    return uint64_t{8} * r.vector_bytes;
}

/* an object of type t copied: a vector's bytes as one value */
void Emitter::copy_object(const Address &to, const Address &from,
                          QualifiedType t)
{
    if (vector(t) && to.align >= 8 && from.align >= 8) {
        const uint64_t size = a.size_of_type(t);
        /* (a long one is memcpy's) */
        if (size <= uint64_t{4} * r.vector_bytes &&
            lane_operations().copy(lane_operand(to), lane_operand(from), size))
            return;
    }
    b->copy(to.at, to.align, from.at, from.align, copy_size(t));
}

bool Emitter::vector(QualifiedType t) const
{
    const Type &k = record(t);
    if (!is_vector_kind(k.kind) || t.cv().has(cv_volatile))
        return false;
    /* (a boolean vector is packed bits) */
    Scalar element = Scalar::I64;
    return scalar_of(k.operand, element) && element != Scalar::Bool;
}

bool Emitter::scalar_of(QualifiedType t, Scalar &s) const
{
    const Type &k = record(t);
    if (k.kind == Type::Kind::Pointer || k.kind == Type::Kind::BlockPointer) {
        s = Scalar::Ptr;
        return true;
    }
    /* [abi:data-member-pointers] the member's offset, -1 null */
    if (data_member_pointer(t)) {
        /* (Microsoft's, of a class without virtual bases, is a four-byte
           offset; one with is more words: not built) */
        s = Scalar::I64;
        if (r.windows) {
            s = Scalar::I32;
            return a.size_of_type(t) == 4;
        }
        return true;
    }
    FundamentalType f = k.fundamental;
    if (k.kind == Type::Kind::Enumeration) {
        Optional<sema::Enumeration> e = a.as_enumeration(t);
        if (!e)
            return false;
        f = e->underlying();
    } else if (k.kind != Type::Kind::Fundamental)
        return false;
    switch (f) {
    case FundamentalType::Bool:
        s = Scalar::Bool;
        return true;
    case FundamentalType::StdNullptrT:
        /* [basic.fundamental]/14: its value is the null pointer's */
        s = Scalar::Ptr;
        return true;
    case FundamentalType::Float:
        s = Scalar::F32;
        return true;
    case FundamentalType::Double:
        s = Scalar::F64;
        return true;
    case FundamentalType::LongDouble:
        s = Scalar::F64;
        return r.target == vir::Target::A64Darwin || r.windows;
    case FundamentalType::BuiltinVaList:
        s = Scalar::Ptr;
        return r.target == vir::Target::A64Darwin;
    case FundamentalType::Char:
    case FundamentalType::SignedChar:
    case FundamentalType::UnsignedChar:
    case FundamentalType::Char8T:
    case FundamentalType::Char16T:
    case FundamentalType::Char32T:
    case FundamentalType::WcharT:
    case FundamentalType::ShortInt:
    case FundamentalType::UnsignedShortInt:
    case FundamentalType::Int:
    case FundamentalType::UnsignedInt:
    case FundamentalType::LongInt:
    case FundamentalType::UnsignedLongInt:
    case FundamentalType::LongLongInt:
    case FundamentalType::UnsignedLongLongInt:
        break;
    default:
        return false;
    }
    unsigned width = fundamental_type_width(r.behavior, f);
    bool is_signed = fundamental_type_is_signed(r.behavior, f);
    static constexpr std::array<std::array<Scalar, 2>, 4> by_width = {{
        {Scalar::U8, Scalar::I8},
        {Scalar::U16, Scalar::I16},
        {Scalar::U32, Scalar::I32},
        {Scalar::U64, Scalar::I64},
    }};
    size_t row = 0;
    switch (width) {
    case 8:
        row = 0;
        break;
    case 16:
        row = 1;
        break;
    case 32:
        row = 2;
        break;
    case 64:
        row = 3;
        break;
    default:
        return false;
    }
    s = by_width[row][is_signed];
    return true;
}

bool Emitter::referee_of(QualifiedType t, QualifiedType &to) const
{
    const Type &k = record(t);
    if (k.kind != Type::Kind::LvalueReference &&
        k.kind != Type::Kind::RvalueReference)
        return false;
    to = k.operand;
    return true;
}

bool Emitter::piece_of(QualifiedType t, Scalar &s) const
{
    QualifiedType to;
    if (referee_of(t, to)) {
        s = Scalar::Ptr;
        return true;
    }
    return scalar_of(t, s);
}

uint32_t Emitter::align_of(QualifiedType t) const
{
    uint64_t align = a.alignment_of_type(t);
    if (!align)
        return 1;
    return static_cast<uint32_t>(align);
}

uint32_t Emitter::pointed_align(QualifiedType t) const
{
    return std::min(align_of(t), a.lowest_typedef_alignment(t));
}

bool Emitter::fields_of(QualifiedType t, uint64_t base,
                        OwnedArray<Field> &out) const
{
    Scalar s = Scalar::I64;
    if (piece_of(t, s)) {
        out.append({.offset = base, .scalar = s});
        return true;
    }
    const Type &k = record(t);
    Wide w = wide_kind(t);
    if (is_int128(w)) {
        out.append({.offset = base, .scalar = Scalar::I64});
        out.append({.offset = base + 8, .scalar = Scalar::I64});
        return true;
    }
    /* SysV: a half is SSE class, but INTEGER if another member shares its
       eightbyte (a union with its bits) */
    if ((w == Wide::Half || w == Wide::Bfloat) &&
        r.target == vir::Target::X8664linux) {
        out.append({.offset = base, .scalar = Scalar::U16, .half = true});
        return true;
    }
    /* SysV 3.2.3: the X87 class: an argument in memory */
    if (w == Wide::X87 && r.target == vir::Target::X8664linux) {
        out.append({.offset = base, .scalar = Scalar::I64, .x87 = true});
        return true;
    }
    /* a quad is a vector register's, like a 16-byte vector but another
       base type of a homogeneous aggregate: marked F64 (argument_of) */
    if (w == Wide::Quad) {
        out.append({.offset = base, .scalar = Scalar::F64, .vector = 16});
        return true;
    }
    /* (lanes no operation is built for travel as the vector they are in; of
       __int128, clang's arm64 has rules of its own: not yet) */
    bool wide_lanes = false;
    if (is_vector_kind(k.kind)) {
        const bool sysv = r.target == vir::Target::X8664linux;
        const Wide lanes = wide_kind(k.operand);
        const bool words = is_int128(lanes);
        /* (no base type of AAPCS64's homogeneous aggregates, and SysV's
           wider ones of __int128 whatever the registers) */
        if (a.size_of_type(t) > 16 && (words || !sysv)) {
            out.append({.offset = base, .memory = true});
            return true;
        }
        if (words && !sysv)
            return false;
        wide_lanes = words || lanes == Wide::Half;
    }
    if (vector(t) || wide_lanes) {
        uint64_t size = a.size_of_type(t);
        Scalar lane = Scalar::I64;
        bool one_double = r.target == vir::Target::X8664linux && size == 8 &&
                          scalar_of(k.operand, lane) && lane == Scalar::F64;
        bool wide_vector = r.target == vir::Target::X8664linux &&
                           (size == 32 || size == 64) && base == 0 &&
                           align_of(t) == size;
        /* [impl.clang] SysV's <1 x double>, as GCC's, is of class MEMORY */
        if (one_double) {
            out.append({.offset = base, .memory = true});
            return true;
        }
        /* (wider and narrower vectors: not yet) */
        if (size != 16 && !wide_vector && size != 8)
            return false;
        out.append({.offset = base,
                    .scalar = Scalar::I64,
                    .vector = static_cast<uint8_t>(size)});
        return true;
    }
    if (k.kind == Type::Kind::Array) {
        uint64_t element = a.size_of_type(k.operand);
        uint64_t size = a.size_of_type(t);
        if (!element)
            return false;
        for (uint64_t at = 0; at < size; at += element)
            if (!fields_of(k.operand, base + at, out))
                return false;
        return true;
    }
    if (k.kind == Type::Kind::Atomic)
        return fields_of(k.operand, base, out);
    /* ([abi:calls] as a structure of its two parts) */
    if (complex(t))
        return fields_of(k.operand, base, out) &&
               fields_of(k.operand, base + a.size_of_type(k.operand), out);
    /* [abi:member-function-pointers] struct { fnptr_t ptr; ptrdiff_t adj; } */
    if (member_function_pointer(t)) {
        out.append({.offset = base, .scalar = Scalar::Ptr});
        out.append({.offset = base + 8, .scalar = Scalar::I64});
        return true;
    }
    if (k.kind != Type::Kind::ClassType)
        return false;
    const Entity &c = a.entity_table[k.entity];
    if (c.details().virtual_base_count)
        return false;
    uint64_t before = out.size(), unnamed = 0;
    const sema::Class walked_class_6 = a.class_of(k.entity);
    for (sema::Base bi : walked_class_6.bases()) {
        const Entity &base_class = a.entity_table[bi];
        if (base_class.virtual_base ||
            !fields_of(base_class.type, base + base_class.details().offset,
                       out))
            return false;
    }
    const sema::Class walked_class_7 = a.class_of(k.entity);
    for (sema::Field m : walked_class_7.members()) {
        const Entity &member = a.entity_table[m];
        /* (the bases' subobjects are members too: walked above) */
        if (member.base_subobject)
            continue;
        if (member.bit_field) {
            /* an integer in every byte it occupies.  An unnamed one is
               padding to SysV, but keeps AAPCS64's aggregate from being
               homogeneous ([impl.clang]) */
            uint64_t width = member.details().bit_width;
            if (!width || (!member.name && r.target == vir::Target::X8664linux))
                continue;
            uint64_t first = member.details().bit_offset;
            for (uint64_t at = first / 8; at <= (first + width - 1) / 8; at++) {
                out.append({.offset = base + at, .scalar = Scalar::U8});
                if (!member.name)
                    unnamed++;
            }
            continue;
        }
        if (!fields_of(member.type, base + member.details().offset, out))
            return false;
    }
    /* (a class of unnamed bit-fields alone is empty to clang: not yet) */
    return !unnamed || out.size() - before > unnamed;
}

/* the type of the one member that is all of a class (of classes so, one
   inside another), else t */
QualifiedType Emitter::sole_member(QualifiedType t) const
{
    const Type &k = record(t);
    if (k.kind != Type::Kind::ClassType)
        return t;
    const Entity &c = a.entity_table[k.entity];
    if (c.details().virtual_base_count || !a.class_of(k.entity).bases().empty())
        return t;
    QualifiedType only = t;
    uint32_t members = 0;
    const sema::Class walked_class_8 = a.class_of(k.entity);
    for (sema::Field m : walked_class_8.members()) {
        const Entity &member = a.entity_table[m];
        if (member.bit_field)
            return t;
        only = member.type;
        members++;
    }
    if (members != 1 || a.size_of_type(only) != a.size_of_type(t) ||
        align_of(only) != align_of(t))
        return t;
    return sole_member(only);
}

bool Emitter::argument_of(QualifiedType t, bool result, Argument &out) const
{
    out = {};
    out.type = t;
    if (piece_of(t, out.scalar))
        return true;
    const Type &k = record(t);
    if (!in_memory(t))
        return false;
    out.aggregate = true;
    uint64_t size = a.size_of_type(t);
    uint32_t align = align_of(t);
    /* (a signature group holds the size in 28 bits and the alignment's
       log2 in 4, SPEC-vir.md 9) */
    /* (SysV: an argument in memory, at the most alignment a group says, as
       the C lowering's) */
    if (r.target == vir::Target::X8664linux && !result && align == 65536 &&
        size < uint64_t{1} << 28 && k.kind == Type::Kind::ClassType &&
        a.passes_in_registers(a.class_of(k.entity))) {
        out.passing = {
            .kind = Passing::Kind::Memory, .size = size, .align = 32768};
        return true;
    }
    if (size >= uint64_t{1} << 28 || align > 32768) {
        /* AAPCS64 B.4: by the address of a copy, which a signature's group
           cannot say for such an alignment */
        if (result || r.target == vir::Target::X8664linux ||
            k.kind != Type::Kind::ClassType || size <= 64 || align > 65536)
            return false;
        out.indirect = true;
        out.scalar = Scalar::Ptr;
        return true;
    }
    if (k.kind == Type::Kind::ClassType &&
        !a.passes_in_registers(a.class_of(k.entity))) {
        /* [abi:calls]: a class non-trivial for the purposes of calls is
           passed by the address of a temporary, returned through it */
        out.indirect = true;
        out.scalar = Scalar::Ptr;
        out.passing = {
            .kind = Passing::Kind::Result, .size = size, .align = align};
        return true;
    }
    if (r.windows) {
        /* [abi:calls] Windows x64: a class of 1, 2, 4 or 8 bytes in one
           integer register, any other by the address of a copy (a result
           through a pointer in rcx); vectors, wide scalars and the like
           are not built yet */
        /* (a vector argument of 16 bytes or more is by the address of a
           copy as any other; one returned is in xmm0, a wider one through
           a pointer) */
        /* (a half itself is in a floating register; a class of one is the
           small class's integer) */
        if (wide(t) &&
            (wide_kind(t) == Wide::Half || wide_kind(t) == Wide::Bfloat))
            return wide_passing(t, result, out.passing);
        /* (by its bytes alone, so lanes without a scalar form, __bf16's,
           pass the same) */
        bool plain_vector =
            is_vector_kind(k.kind) && !bool_vector(t) && size >= 16;
        if ((plain_vector || (wide(t) && is_int128(wide_kind(t)))) && result &&
            size == 16) {
            /* (clang's: a 16-byte vector or __int128 result is in xmm0) */
            out.passing = {.kind = Passing::Kind::Registers,
                           .pieces = 1,
                           .classes = {vir::VirClassV128},
                           .size = 16,
                           .align = align};
            return true;
        }
        bool small = size == 1 || size == 2 || size == 4 || size == 8;
        /* (a vector of 8 bytes or less is one integer register, as clang's
           Windows x64: the bits of a small aggregate) */
        /* (of integer lanes: floating lanes are passed in a vector register
           there, which this lowering does not give a small vector) */
        Scalar lane = Scalar::I64;
        bool small_vector = is_vector_kind(k.kind) && !plain_vector && small &&
                            !bool_vector(t) && scalar_of(k.operand, lane) &&
                            !::codegen::gen::scalar_is_float(lane);
        if ((wide(t) && !is_int128(wide_kind(t))) ||
            (is_vector_kind(k.kind) && !plain_vector && !small_vector) ||
            va_list_record(t) || bool_vector(t))
            return false;
        /* (a _Complex float is eight bytes, one integer register, as the C
           lowering passes it; a _Complex double is sixteen: memory) */
        bool complex_float = k.kind == Type::Kind::Complex && size == 8;
        /* (a member function pointer, a class to the convention) */
        bool class_like = k.kind == Type::Kind::ClassType ||
                          k.kind == Type::Kind::PointerToMember;
        if ((small && class_like) || small_vector || complex_float) {
            out.passing = {.kind = Passing::Kind::Registers,
                           .pieces = 1,
                           .classes = {vir::VirClassInt},
                           .size = size,
                           .align = align};
            return true;
        }
        Passing::Kind kind = Passing::Kind::Memory;
        if (result)
            kind = Passing::Kind::Result;
        out.passing = {.kind = kind, .size = size, .align = align};
        return true;
    }
    if (va_list_record(t)) {
        out.passing.kind = Passing::Kind::Memory;
        if (result)
            out.passing.kind = Passing::Kind::Result;
        out.passing.size = size;
        out.passing.align = align;
        return true;
    }
    /* (x86-64 passes up to 64 packed bits as it does 8 bytes) */
    if (bool_vector(t))
        return r.target == vir::Target::X8664linux && size <= 8 &&
               vector_passing(t, result, out.passing);
    if (lone_half(t)) {
        out.passing =
            passing_of(Wide::Half, r.target == vir::Target::X8664linux, result);
        return true;
    }
    if (is_vector_kind(k.kind))
        return vector_passing(t, result, out.passing);
    if (wide(t))
        return wide_passing(t, result, out.passing);
    /* a class of one __int128 or quad word alone travels as it does */
    if (QualifiedType only = sole_member(t); only != t && wide(only))
        return wide_passing(only, result, out.passing);
    if (size > 64) {
        /* larger than any register aggregate (AAPCS64's homogeneous
           aggregate of four quad words, SysV's two eightbytes): in memory,
           without listing a large layout's fields */
        Passing::Kind kind = Passing::Kind::Memory;
        if (result)
            kind = Passing::Kind::Result;
        out.passing = {.kind = kind, .size = size, .align = align};
        return true;
    }
    /* SysV 3.2.3: a _Complex long double is the COMPLEX_X87 class, returned
       in st(0) and st(1) (each a v128 piece of VIR's, vir::GROUP_X87) */
    if (result && r.target == vir::Target::X8664linux && complex(t) &&
        wide_kind(k.operand) == Wide::X87) {
        out.passing = {.kind = Passing::Kind::Registers,
                       .pieces = 2,
                       .classes = {vir::VirClassV128, vir::VirClassV128},
                       .offsets = {0, 16},
                       .size = 32,
                       .align = 16,
                       .x87 = true};
        return true;
    }
    OwnedArray<Field> fields;
    if (!fields_of(t, 0, fields))
        return false;
    for (const Field &x : fields)
        if (x.x87) {
            /* (a class of the long double alone is a result in st(0): not
               built) */
            if (result && size <= 16)
                return false;
            Passing::Kind where = Passing::Kind::Memory;
            if (result)
                where = Passing::Kind::Result;
            out.passing = {.kind = where, .size = size, .align = align};
            return true;
        }
    /* (quads and 16-byte vectors together: not homogeneous, not built) */
    bool quads = false, vectors = false;
    for (const Field &x : fields)
        if (x.vector == 16 && x.scalar == Scalar::F64)
            quads = true;
        else if (x.vector == 16)
            vectors = true;
    if (quads && vectors)
        return false;
    /* (the registers' alignment on arm64 is the members', not the class's) */
    if (r.target != vir::Target::X8664linux && align == 16 && size <= 16 &&
        !needs_even_pair(t))
        align = 8;
    ::codegen::gen::PassingRules convention = {.target = r.target,
                                               .vector_bytes = r.vector_bytes};
    return convention.aggregate(
        fields.data(), fields.size(),
        {.size = size, .align = align, .natural_align = align}, result,
        out.passing);
}

} // namespace cplusplus::codegen::virbuild
