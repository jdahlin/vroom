/*
 * calls.cpp: what C's functions are given and give (PassingRules), and their calls
 * (doc/PLAN-c-lowering.md).
 */
#include <algorithm>
#include <array>
#include <optional>
#include <stdint.h>
#include <string.h>
#include <string_view>

#include "frontend/lex/lex.h"
#include "lowering.h"
#include "port/intern.h"

namespace cc::lower
{

using codegen::gen::Binary;
using codegen::gen::Compare;
using codegen::gen::PassingRules;
using Kind = AstNodeKind;
using Values = common::Owned<common::vector<Value>>;

/* ---------------- classes of arguments and results ---------------- */

/* the scalars an object of type t at offset `base` is made of; false: one that Scalar has none for */
bool Lowering::fields_of(AstQualifiedType t, uint64_t base,
                         common::vector<codegen::gen::Field> &out) const
{
    /* ([impl.clang], SysV: the psABI has no class for _Atomic, clang MEMORY) */
    if (is_atomic(t) && target == vir::Target::X8664linux) {
        out.push_back({.offset = base, .memory = true});
        return true;
    }
    if (const auto s = scalar_of(t)) {
        out.push_back({.offset = base, .scalar = *s});
        return true;
    }
    switch (wide_kind(t)) {
    case WideKind::None:
        break;
    case WideKind::Half:
    case WideKind::Bfloat:
        out.push_back({.offset = base, .scalar = Scalar::U16, .half = true});
        return true;
    case WideKind::X87:
        out.push_back({.offset = base, .scalar = Scalar::I64, .x87 = true});
        return true;
    case WideKind::Binary128:
        out.push_back({.offset = base, .scalar = Scalar::F64, .vector = 16});
        return true;
    case WideKind::Big:
        out.push_back({.offset = base, .memory = true});
        return true;
    default:
        out.push_back(
            {.offset = base, .scalar = Scalar::I64, .wide_integer = true});
        out.push_back({.offset = base + 8, .scalar = Scalar::I64});
        return true;
    }
    if (is_vector(t))
        return vector_fields(t, base, out);
    const Ctype &type = type_of(t);
    if (type.kind == AstTypeKind::Array) {
        const uint64_t size = type_of(type.base).size;
        /* (psABI 3.2.3: what has an unaligned field is passed in memory, one without elements too) */
        if (target == vir::Target::X8664linux && !type.n &&
            base % std::max(type_of(type.base).align, 1U)) {
            out.push_back({.offset = base, .memory = true});
            return true;
        }
        /* (AAPCS64, [impl.clang]: it keeps a record from being homogeneous) */
        if (!type.n) {
            out.push_back({.offset = base, .no_elements = true});
            return true;
        }
        /* ([impl.clang], SysV: over 16 bytes, of several elements, it gives its record's class nothing: a union's vector
           may still be in a register) */
        if (target == vir::Target::X8664linux && type.size > 16 && type.n != 1)
            return true;
        for (uint64_t i = 0; i < type.n; i++)
            if (!fields_of(type.base, base + i * size, out))
                return false;
        return true;
    }
    if (!is_record(t))
        return false;
    if (target == vir::Target::X8664linux && sysv_in_memory(t)) {
        out.push_back({.offset = base, .memory = true});
        return true;
    }
    const uint32_t first = out.size();
    for (const Field &f : unit->types.tags[type.aux].fields_range()) {
        if (!f.bitfield) {
            if (!fields_of(f.ty, base + f.off / 8, out))
                return false;
            continue;
        }
        /* (C's unnamed bit-fields are in no class) */
        if (!f.name || !f.width)
            continue;
        /* (WebAssembly, [impl.clang]: as a member of the type it is declared with) */
        if (vir::target_is_wasm(target)) {
            if (!fields_of(f.ty, base + f.off / 8, out))
                return false;
            continue;
        }
        for (uint64_t byte = f.off / 8; byte <= (f.off + f.width - 1) / 8;
             byte++)
            out.push_back({.offset = base + byte, .scalar = Scalar::U8});
    }
    /* (SysV 3.2.3, "post merger cleanup": over 16 bytes, SSE and SSEUPs (a vector at its start), or in memory, a
       member's class too) */
    bool memory = target == vir::Target::X8664linux && type.size > 16;
    for (uint32_t i = first; i < out.size(); i++)
        memory = memory && (out[i].vector < 16 || out[i].offset != base);
    if (memory)
        out.push_back({.offset = base, .memory = true});
    return true;
}

/* [impl.clang], SysV: a record of class MEMORY for its form alone: one that ends in a flexible array; one of over 16
   bytes, no union, with a member of another size, an empty one too */
bool Lowering::sysv_in_memory(AstQualifiedType t) const
{
    const Ctype &type = type_of(t);
    if (ends_in_flexible_array(t))
        return true;
    if (type.size <= 16 || type.kind == AstTypeKind::Union)
        return false;
    for (const Field &f : unit->types.tags[type.aux].fields_range())
        if ((!f.bitfield || f.name) &&
            (f.bitfield || type_of(f.ty).size != type.size))
            return true;
    return false;
}

/* (one that holds such a record does too) */
bool Lowering::ends_in_flexible_array(AstQualifiedType t) const
{
    const Ctype &type = type_of(t);
    if (type.kind == AstTypeKind::Array)
        return ends_in_flexible_array(type.base);
    if (!is_record(t))
        return false;
    const Tag &tag = unit->types.tags[type.aux];
    if (tag.flags & AstRecordFlagFlexible)
        return true;
    for (const Field &f : tag.fields_range())
        if (!f.bitfield && ends_in_flexible_array(f.ty))
            return true;
    return false;
}

AstQualifiedType Lowering::only_bits(AstQualifiedType t) const
{
    const Ctype &type = type_of(t);
    if (is_vector(t))
        return type_of(type.base).kind == AstTypeKind::Bool ? t : 0;
    if (type.kind == AstTypeKind::Array)
        return type_of(type.base).size == type.size ? only_bits(type.base) : 0;
    if (!is_record(t))
        return 0;
    AstQualifiedType only = 0;
    for (const Field &f : unit->types.tags[type.aux].fields_range()) {
        if (f.bitfield ? !f.width : !type_of(f.ty).size)
            continue;
        if (only || f.off || f.bitfield)
            return 0;
        only = f.ty;
    }
    return only && type_of(only).size == type.size ? only_bits(only) : 0;
}

bool Lowering::passed_as(AstQualifiedType t, bool result, bool by_microsoft,
                         Passed &out)
{
    const bool outer = std::exchange(microsoft, by_microsoft);
    const bool made = passed_as(t, result, out);
    microsoft = outer;
    return made;
}

bool Lowering::passed_as(AstQualifiedType t, bool result, Passed &out)
{
    if (const auto s = scalar_of(t)) {
        out = {.scalar = *s};
        return true;
    }
    if (const WideKind kind = wide_kind(t);
        kind != WideKind::None && kind != WideKind::Big) {
        out.is_object = true;
        out.passing = codegen::gen::wide_passing(rules(), kind, result);
        return true;
    }
    if (is_vector(t)) {
        out.is_object = true;
        if (vector_passed_as(t, result, out.passing))
            return true;
        decline("a vector passed so");
        return false;
    }
    const Ctype &type = type_of(t);
    if (wide_kind(t) == WideKind::Big) {
        const codegen::gen::Extent whole = {.size = type.size,
                                            .align = type.align,
                                            .natural_align = type.align};
        codegen::gen::Field field = {.memory = true};
        out.is_object = true;
        if (rules().aggregate(&field, 1, whole, result, out.passing))
            return true;
    }
    if (!is_record(t)) {
        decline("an argument or a result of this type");
        return false;
    }
    const Tag &tag = unit->types.tags[type.aux];
    /* [ext:gnu_attributes] a transparent union: as its first member */
    if ((type.flags & AstTypeFlagTransparent) && !result &&
        tag.fields_range().begin() != tag.fields_range().end()) {
        if (!passed_as(tag.fields_range().begin()->ty, false, out))
            return false;
        return out.is_object || as_object(out, microsoft);
    }
    /* [impl.clang], SysV: a vector of bool alone in a record is passed as it is */
    if (target == vir::Target::X8664linux && !microsoft && type.size > 8)
        if (const AstQualifiedType lone = only_bits(t); lone)
            return passed_as(lone, result, out);
    const codegen::gen::Extent extent = {
        .size = type.size,
        .align = type.align,
        .natural_align =
            std::max<uint32_t>(unit->types.tags[type.aux].ualign, 1)};
    const PassingRules how = rules();
    out.is_object = true;
    if (is_atomic(t) && how.atomic_aggregate(extent, result, out.passing))
        return true;
    /* (psABI 3.2.3: class COMPLEX_X87) */
    if (!microsoft && (tag.flags & AstRecordFlagComplex) &&
        wide_kind(tag.f[0].ty) == WideKind::X87) {
        out.passing = how.extended(codegen::gen::Extended::X87Complex, result);
        return true;
    }
    if (target == vir::Target::X8664linux && !microsoft &&
        ends_in_flexible_array(t)) {
        out.passing = PassingRules::in_memory(extent, result);
        return true;
    }
    if (how.aggregate_by_size(extent, result, out.passing))
        return true;
    common::Owned<common::vector<codegen::gen::Field>> fields;
    if (fields_of(t, 0, fields) && how.aggregate(fields.data(), fields.size(),
                                                 extent, result, out.passing))
        return true;
    decline("a record passed in registers that are not scalars'");
    return false;
}

/* an object of one scalar is passed as the scalar is */
bool Lowering::as_object(Passed &p, bool by_microsoft)
{
    uint32_t size = codegen::gen::scalar_size(p.scalar);
    if (p.scalar == Scalar::Ptr)
        size = codegen::gen::pointer_bytes(target);
    const codegen::gen::Extent extent = {
        .size = size, .align = size, .natural_align = size};
    codegen::gen::Field whole = {.scalar = p.scalar};
    PassingRules its = rules();
    its.microsoft = by_microsoft;
    p.is_object = true;
    if (its.aggregate_by_size(extent, false, p.passing) ||
        its.aggregate(&whole, 1, extent, false, p.passing)) {
        p.passing.stack_unit = 1;
        return true;
    }
    decline("an object of this scalar as an argument");
    return false;
}

void Lowering::pass_variadic(Passed &p) const
{
    if (p.is_object)
        p.passing = rules().variadic(p.passing);
    else
        p.is_bits = target == vir::Target::A64Windows &&
                    codegen::gen::scalar_is_float(p.scalar);
}

void Lowering::set_convention(codegen::gen::Signature &signature,
                              FunctionAbi convention)
{
    if (convention == FunctionAbi::Ms)
        signature.microsoft();
    else if (convention == FunctionAbi::Sysv)
        signature.system_v();
    else if (convention == FunctionAbi::PreserveNone)
        signature.preserve_none();
}

/* whether `callee` takes, or gives back, a t as p says: a wide vector's registers depend on the target features, and
   those of a function called may not be the caller's */
bool Lowering::passed_alike(AstQualifiedType t, bool result, const Passed &p,
                            SymbolId callee)
{
    const uint32_t bytes = registers_of(callee).bytes;
    if (!p.is_object || bytes == registers.bytes)
        return true;
    const uint32_t ours = std::exchange(registers.bytes, bytes);
    Passed theirs;
    const bool known = passed_as(t, result, theirs);
    registers.bytes = ours;
    if (known && theirs.passing.kind == p.passing.kind &&
        theirs.passing.pieces == p.passing.pieces &&
        theirs.passing.bits == p.passing.bits &&
        theirs.passing.classes == p.passing.classes)
        return true;
    refuse(location,
           "x86-64: AVX vector argument or return ABI differs between caller "
           "and callee (their target features differ)");
    return false;
}

/* every parameter is read before any other instruction; then each has its slot */
bool Lowering::parameters(BodyTree body, const common::vector<Passed> &passed,
                          bool is_promoted)
{
    Values incoming;
    uint32_t group = 0;
    for (const Passed &p : passed) {
        if (!p.is_object)
            incoming.push_back(b->parameter(group++, p.piece()));
        else if (p.passing.kind != Passing::Kind::Registers)
            incoming.push_back(b->parameter(group++, Scalar::Ptr));
        else {
            codegen::gen::Pieces pieces;
            group = b->parameter_pieces(group, p.passing, pieces.data());
            for (uint32_t k = 0; k < p.passing.pieces; k++)
                incoming.push_back(pieces[k]);
        }
    }
    if (returned.is_object && returned.passing.kind == Passing::Kind::Result)
        result_object = b->result_pointer();
    uint32_t at = 0;
    for (uint32_t i = 0; i < passed.size(); i++) {
        const SymbolId s = body.parameter(i);
        const Passed &p = passed[i];
        const AstQualifiedType t = symbol(s).ty;
        const uint32_t align = object_alignment(s);
        Value home;
        if (p.is_object && p.passing.kind != Passing::Kind::Registers) {
            /* (the caller's copy is the parameter; at -O0 a debugger finds it by a slot with its address) */
            home = incoming[at++];
            if (!unit->o->opt) {
                const Value held = b->slot(8, 8);
                uint32_t described = 0;
                if (unit->o->debug)
                    described = static_cast<uint32_t>(s);
                b->describe(held, described, true, true);
                b->store({.address = held, .scalar = Scalar::Ptr, .align = 8},
                         home);
            }
        } else if (p.is_object) {
            home = slot(type_of(t).size, align, slot_holds(t));
            b->store_pieces(p.passing, home, align, &incoming[at]);
            at += p.passing.pieces;
        } else {
            home = slot(type_of(t).size, align);
            Value given = b->from_piece(incoming[at++], p.piece());
            if (p.is_bits)
                given = b->bitcast(given, codegen::gen::scalar_type(p.scalar));
            const Scalar declared = scalar(t);
            if (is_promoted)
                given = b->convert(given, p.scalar, declared);
            b->store({.address = home,
                      .scalar = declared,
                      .align = align,
                      .tag = alias_tag(t)},
                     given);
        }
        place_local(s, home);
    }
    return !is_declined();
}

void Lowering::return_statement(ValueTree s)
{
    const Tree v = s.value();
    if (!v || type_of(v.type()).kind == AstTypeKind::Void) {
        if (v)
            discard(v);
        leave_scopes(innermost, 0, true);
        if (!is_declined())
            return_zero();
        return;
    }
    if (type_of(result_type).kind == AstTypeKind::Void) {
        discard(v);
        leave_scopes(innermost, 0, true);
        if (!is_declined())
            b->return_void();
        return;
    }
    if (!returned.is_object) {
        const Value made = value(v);
        leave_scopes(innermost, 0, true);
        if (!is_declined())
            b->return_scalar(made, returned.scalar);
        return;
    }
    const Value from = object(v);
    if (is_declined())
        return;
    /* (a local is its own result, as clang's: the cleanups' changes of it are seen) */
    const bool is_own = v.kind() == Kind::Variable &&
                        is_local(as<VariableTree>(v).symbol()) &&
                        !is_volatile(v.type());
    if (is_own)
        leave_scopes(innermost, 0, true);
    const Ctype &type = type_of(result_type);
    /* (a typedef of the type may say another) */
    const uint32_t align = type_of(v.type()).align;
    codegen::gen::Pieces pieces;
    if (returned.passing.kind == Passing::Kind::Registers)
        b->load_pieces(returned.passing, from, align, pieces.data());
    else
        copy_object({.address = result_object, .align = type.align},
                    {.address = from, .align = align}, result_type);
    if (!is_own)
        leave_scopes(innermost, 0, true);
    if (!is_declined())
        b->return_pieces(returned.passing, pieces.data());
}

/* a return without a value: C11 6.9.1p12 leaves it to the caller not to read one, and 5.1.2.2.3 has main give 0 */
void Lowering::return_zero()
{
    if (type_of(result_type).kind == AstTypeKind::Void) {
        b->return_void();
        return;
    }
    if (!returned.is_object) {
        b->return_scalar(integer(0, returned.scalar), returned.scalar);
        return;
    }
    codegen::gen::Pieces pieces;
    if (returned.passing.kind == Passing::Kind::Registers)
        b->load_pieces(returned.passing, record_slot(result_type),
                       type_of(result_type).align, pieces.data());
    b->return_pieces(returned.passing, pieces.data());
}

/* ---------------- calls ---------------- */

void Lowering::argument(Tree e, const Passed &p, common::vector<Value> &out)
{
    if (!p.is_object) {
        Value v = value(e);
        if (is_declined())
            return;
        if (p.is_bits)
            v = b->bitcast(v, codegen::gen::scalar_type(p.piece()));
        out.push_back(b->to_piece(v, p.piece()));
        return;
    }
    const Value from = object(e);
    if (is_declined())
        return;
    const Ctype &type = type_of(e.type());
    if (p.passing.kind == Passing::Kind::Registers) {
        codegen::gen::Pieces pieces;
        b->load_pieces(p.passing, from, type.align, pieces.data());
        for (uint32_t k = 0; k < p.passing.pieces; k++)
            out.push_back(pieces[k]);
        return;
    }
    /* (the callee's to write, and the arguments after it may write the original) */
    const uint32_t align = std::max(type.align, p.passing.align);
    const Value copy = slot(type.size, align);
    copy_object({.address = copy, .align = align},
                {.address = from, .align = type.align}, e.type());
    out.push_back(copy);
}

bool Lowering::memory_call(TreeList arguments, LibraryKind kind, Value &out)
{
    if (kind < LibraryKind::Memcpy || kind > LibraryKind::Memset ||
        arguments.size() != 3)
        return false;
    const auto size = constant(arguments[2]);
    if (!size || *size < 0 || *size > 64)
        return false;
    const auto bytes = static_cast<uint64_t>(*size);
    std::optional<I128> byte;
    if (kind == LibraryKind::Memset) {
        byte = constant(arguments[1]);
        if (!byte)
            return false;
    }
    out = value(arguments[0]);
    if (is_declined())
        return true;
    if (byte) {
        b->fill(out, 1, static_cast<uint8_t>(*byte), bytes);
        return true;
    }
    Value from = value(arguments[1]);
    if (is_declined())
        return true;
    if (kind == LibraryKind::Memmove && bytes) {
        /* (the two may overlap) */
        const Value between = slot(bytes, 8);
        b->copy(between, 8, from, 1, bytes);
        from = between;
    }
    b->copy(out, 1, from, 1, bytes);
    return true;
}

bool Lowering::is_underscore_setjmp(SymbolId callee) const
{
    const Sym &y = symbol(callee);
    const port::Vident &name = port::intern_ents[y.name];
    return !y.body && y.sc != AstStorageClass::Static &&
           (std::string_view(name.s, name.len) == "_setjmp" ||
            std::string_view(name.s, name.len) == "_setjmpex");
}

/* the function that a call names, if it does */
std::optional<SymbolId> Lowering::called(CallTree e) const
{
    Tree callee = e.callee();
    if ((callee.kind() == Kind::Cast &&
         as<CastTree>(callee).cast() == AstCastKind::FunctionDecay) ||
        callee.kind() == Kind::Address)
        callee = as<OperandTree>(callee).operand();
    if (callee.kind() != Kind::Variable ||
        type_of(callee.type()).kind != AstTypeKind::Function)
        return {};
    return canonical(as<VariableTree>(callee).symbol());
}

/* [impl.clang]: memcpy, memmove and memset that a header declares are the library's at -O1 and up, but under
   -fno-builtin */
LibraryKind Lowering::memory_function(SymbolId callee) const
{
    const Sym &y = symbol(callee);
    if (!unit->o->opt || unit->o->no_builtin ||
        y.sc == AstStorageClass::Static || !(y.flags & AstSymbolFlagGlobal) ||
        (y.attrs && unit->attr[y.attrs].asmname))
        return LibraryKind::Other;
    for (const uint64_t disabled : unit->o->disabled_builtins)
        if (disabled)
            return LibraryKind::Other;
    const port::Vident &name = port::intern_ents[y.name];
    const std::string_view text(name.s, name.len);
    if (text == "memcpy")
        return LibraryKind::Memcpy;
    if (text == "memmove")
        return LibraryKind::Memmove;
    if (text == "memset")
        return LibraryKind::Memset;
    return LibraryKind::Other;
}

/* strcmp("a", "b") of two literals */
std::optional<I128> Lowering::literals_compared(CallTree e) const
{
    const auto named = called(e);
    const TreeList arguments = e.arguments();
    if (!named || arguments.size() != 2 ||
        symbol(*named).kind != AstSymbolKind::Builtin ||
        builtin_library_kind(symbol(*named).val) != LibraryKind::Strcmp)
        return {};
    std::array<const Cstr *, 2> texts{};
    for (uint32_t i = 0; i < 2; i++) {
        Tree a = arguments[i];
        while (a.kind() == Kind::Cast)
            a = as<CastTree>(a).operand();
        if (a.kind() != Kind::String)
            return {};
        texts[i] = &unit->strs[as<StringTree>(a).string()];
        if (texts[i]->esz != 1)
            return {};
    }
    const int order = strcmp(texts[0]->s, texts[1]->s);
    return (order > 0) - (order < 0);
}

void Lowering::note_written(Tree e)
{
    if (preserves_registers && e.kind() == Kind::Variable)
        written.push_back(as<VariableTree>(e).symbol());
}

/* [ext:gnu_attributes] The callee of a preserve_most or preserve_all caller has the same convention.  On x86-64 the
   caller also gives its own caller back the registers it entered with, before the jump, and the arguments' are among
   them (not on arm64): every argument is the caller's parameter at that place, never written.  (clang 23 overwrites any
   other argument) */
std::string_view Lowering::preserved_frame(CallTree e,
                                           std::optional<SymbolId> named)
{
    AstPreserve theirs = AstPreserve::Nothing;
    if (named && symbol(*named).attrs)
        theirs = unit->attr[symbol(*named).attrs].preserve;
    if (theirs != unit->attr[symbol(function).attrs].preserve)
        return "preserve_most: a callee with another calling convention";
    if (target != vir::Target::X8664linux)
        return {};
    const auto body = as<BodyTree>(Tree(unit, symbol(function).body));
    const TreeList arguments = e.arguments();
    for (uint32_t i = 0; i < arguments.size(); i++) {
        Tree a = arguments[i];
        while (a.kind() == Kind::Cast)
            a = as<CastTree>(a).operand();
        if (i >= body.parameter_count() || a.kind() != Kind::Variable ||
            as<VariableTree>(a).symbol() != body.parameter(i) ||
            (symbol(body.parameter(i)).flags & AstSymbolFlagAddressTaken) ||
            is_volatile(a.type()))
            return "preserve_most: an argument that is not the caller's own "
                   "parameter passed on unchanged";
        passed_on.push_back(body.parameter(i));
    }
    return {};
}

/* a call that `musttail` asks for is a jump at every level, or an error: never an ordinary call */
void Lowering::refuse_musttail(uint32_t at, std::string_view why)
{
    refuse(at, "cannot guarantee the tail call 'musttail' requires: %.*s",
           static_cast<int>(why.size()), why.data());
}

std::string_view Lowering::kept_frame(CallTree e, std::optional<SymbolId> named)
{
    for (uint32_t n = innermost; n; n = scopes[n - 1].parent)
        if (!scopes[n - 1].stack.id)
            return "an object to destroy after the call";
    const Sym &own = symbol(function);
    AstPreserve preserve = AstPreserve::Nothing;
    bool is_instrumented = unit->o->instrument;
    if (own.attrs) {
        const Attrs &asked = unit->attr[own.attrs];
        preserve = asked.preserve;
        is_instrumented &= !asked.noinstr;
    }
    if (is_instrumented)
        return "-finstrument-functions";
    if (named && symbol(*named).kind == AstSymbolKind::Builtin)
        return "a builtin function";
    if (preserve == AstPreserve::Nothing)
        return {};
    return preserved_frame(e, named);
}

Value Lowering::call(CallTree e, Value into)
{
    Tree callee = e.callee();
    const TreeList arguments = e.arguments();
    uint32_t count = arguments.size();
    AstQualifiedType function_type = callee.type();
    if (is_pointer(function_type))
        function_type = type_of(function_type).base;
    const Ctype &type = type_of(function_type);
    const std::optional<SymbolId> named = called(e);
    if (e.is_musttail())
        if (const std::string_view why = kept_frame(e, named); !why.empty()) {
            refuse_musttail(e.location(), why);
            return {};
        }
    const FunctionAbi convention = func_abi(unit, function_type);
    const bool by_microsoft = convention == FunctionAbi::Ms;
    Value to;
    bool is_noreturn = false;
    bool is_variadic = type.flags & AstTypeFlagVariadic;
    /* (one without a prototype may be of a variadic function: x86-64's %al counts for it) */
    if (type.flags & AstTypeFlagNoPrototype)
        is_variadic =
            !vir::target_is_wasm(target) && (!named || !symbol(*named).body);
    if (named) {
        const Sym &y = symbol(*named);
        is_noreturn = y.flags & AstSymbolFlagNoreturn;
        if (y.body && (y.flags & AstSymbolFlagAlwaysInline)) {
            const X86Features needed =
                x86_features_get(unit, static_cast<uint32_t>(*named));
            const X86Features ours =
                x86_features_get(unit, static_cast<uint32_t>(function));
            for (unsigned bit = 0; bit < X86_FEATURE_COUNT; bit++)
                if (x86_feature_has(needed, bit) && !x86_feature_has(ours, bit))
                    refuse(e.callee().location(),
                           "always_inline function requires target feature "
                           "'%s', but the caller is compiled without it",
                           x86_feature_names[bit]);
            if (is_declined())
                return {};
        }
        if (y.kind == AstSymbolKind::Builtin) {
            int64_t library = y.val;
            LibraryKind kind = builtin_library_kind(library);
            if (kind == LibraryKind::Checked) {
                /* memcpy_chk and the like, whose last argument is the object's size */
                const auto object = constant(arguments[count - 1]);
                std::optional<I128> length;
                if (count >= 4)
                    length = constant(arguments[count - 2]);
                const int64_t unchecked = builtin_checked_simplify(
                    library, static_cast<int>(count), object.has_value(),
                    static_cast<uint64_t>(object.value_or(0)),
                    length.has_value(),
                    static_cast<uint64_t>(length.value_or(0)));
                if (unchecked >= 0 && object) {
                    library = unchecked;
                    kind = builtin_library_kind(library);
                    count--;
                }
            }
            Value made;
            if (memory_call(arguments.first(count), kind, made))
                return made;
            if (const auto compared = literals_compared(e))
                return integer(*compared, Scalar::I32);
            to = b->symbol_address(
                ast_reference_library(static_cast<uint32_t>(library)));
        } else {
            Value made;
            if (memory_call(arguments, memory_function(*named), made))
                return made;
            to = b->symbol_address(static_cast<uint32_t>(*named));
        }
    } else {
        to = value(callee);
    }
    if (is_declined())
        return {};
    Passed result;
    const bool is_void = type_of(type.base).kind == AstTypeKind::Void;
    if (!is_void && !passed_as(type.base, true, by_microsoft, result))
        return {};
    if (!is_void && !by_microsoft && named &&
        !passed_alike(type.base, true, result, *named))
        return {};
    codegen::gen::Signature signature;
    set_convention(signature, convention);
    if (result.is_object)
        signature.result(result.passing);
    else if (!is_void)
        signature.result(result.scalar);
    if (is_variadic)
        signature.variadic();
    Values pieces;
    Value made;
    bool in_frame =
        result.is_object && result.passing.kind != Passing::Kind::Registers;
    if (result.is_object) {
        made = into.id ? into : record_slot(type.base);
        if (result.passing.kind == Passing::Kind::Result)
            pieces.push_back(made);
    }
    for (uint32_t i = 0; i < count; i++) {
        const Tree a = arguments[i];
        Passed p;
        if (!passed_as(a.type(), false, by_microsoft, p))
            return {};
        const bool unnamed = (type.flags & AstTypeFlagVariadic) && i >= type.n;
        if (named && !is_variadic && !by_microsoft &&
            !passed_alike(a.type(), false, p, *named))
            return {};
        if (unnamed && p.is_object)
            p.passing = PassingRules::unnamed(p.passing);
        if (unnamed && p.is_object && p.passing.is_arguments()) {
            decline("a vector of bool whose lanes are apart, through ...");
            return {};
        }
        if (type.flags & AstTypeFlagVariadic)
            pass_variadic(p);
        if (p.is_object)
            signature.parameter(p.passing, unnamed);
        else
            signature.parameter(p.piece(), unnamed);
        in_frame |= p.is_object && p.passing.kind != Passing::Kind::Registers;
        argument(a, p, pieces);
        if (is_declined())
            return {};
    }
    /* Windows' _setjmp(buffer) is told its caller's frame too, which longjmp unwinds to, as cl and clang do (MinGW's
       header passes it itself: two arguments) */
    if (is_windows && named && count == 1 && !e.is_musttail() &&
        is_underscore_setjmp(*named)) {
        signature.parameter(Scalar::Ptr);
        pieces.push_back(b->to_piece(b->jump_frame(), Scalar::Ptr));
    }
    if (e.is_musttail()) {
        /* (a copy is in the frame that goes) */
        if (in_frame) {
            refuse_musttail(e.location(), "an argument or a result in memory");
            return {};
        }
        b->musttail_next();
    }
    /* (at the name called, as clang's: the call's own place is its parenthesis) */
    b->location(e.callee().location() ? e.callee().location() : e.location());
    if (innermost && !e.is_musttail() &&
        !(named && (symbol(*named).flags & AstSymbolFlagNothrow)))
        b->unwind_to(landing_pad(innermost));
    Value given;
    if (result.is_object) {
        codegen::gen::Pieces back;
        b->call(to, signature, pieces.data(), pieces.size(), &result.passing,
                back.data());
        if (result.passing.kind == Passing::Kind::Registers)
            b->store_pieces(result.passing, made, type_of(type.base).align,
                            back.data());
        given = made;
    } else {
        given = b->call(to, signature, pieces.data(), pieces.size(),
                        result.scalar, !is_void);
        if (!is_void)
            given = b->from_piece(given, result.scalar);
    }
    b->unwind_to({});
    if (is_noreturn) {
        b->trap();
        if (is_void || !result.is_object)
            return integer(0, result.scalar);
        return made;
    }
    if (is_void)
        return b->integer(vir::Type::I32, 0);
    return given;
}

/* ---------------- builtins ---------------- */

/* a va_list is an array, which its name is the address of, or a parameter that points to one */
Value Lowering::list_address(Tree list)
{
    if (is_pointer(list.type())) {
        /* (Windows x64's is a pointer to the next argument) */
        if (!is_record(type_of(list.type()).base))
            return lvalue(list).address;
        return value(list);
    }
    return lvalue(list).address;
}

Value Lowering::variadic_argument(OperandTree e)
{
    const AstQualifiedType list_type = e.operand().type();
    const bool by_microsoft = target == vir::Target::X8664linux &&
                              is_pointer(list_type) &&
                              !is_record(type_of(list_type).base);
    Passed p;
    if (!passed_as(e.type(), false, by_microsoft, p))
        return {};
    Passing how = p.passing;
    if (!p.is_object) {
        Passed held = p;
        if (!as_object(held, by_microsoft))
            return {};
        how = held.passing;
        how.stack_unit = 8;
    }
    how = rules().variadic(PassingRules::unnamed(how));
    if (how.is_arguments()) {
        decline("va_arg of a vector of bool whose lanes are apart");
        return {};
    }
    const Value list = list_address(e.operand());
    if (is_declined())
        return {};
    const Value at = b->next_argument(list, how, by_microsoft);
    if (!at.id) {
        decline("va_arg on this target");
        return {};
    }
    const uint32_t align = std::min<uint32_t>(how.align, 8);
    if (!p.is_object)
        return b->load({.address = at, .scalar = p.scalar, .align = align});
    const Ctype &type = type_of(e.type());
    const Value made = record_slot(e.type());
    b->copy(made, type.align, at, align, type.size);
    return made;
}

} // namespace cc::lower
