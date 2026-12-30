/*
 * evaluate.cpp: a constant's value that is more than the arithmetic
 * constant.cpp does: a function of it is made, and VIR's interpreter runs it
 * with the functions it calls (vir/interpret.h; reference.const-eval).
 */
module;

#include <algorithm>
#include <bit>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <string_view>
#include <utility>
#include "common/fail.h"

module rust;

import :internal;
import :check;
import :lower;

extern "C++" {

namespace rust
{

namespace
{

/* a run, and what it finds of the crate */
struct Run {
    CrateLowering &crate;
    /* what its result is, and where that goes */
    Type *type;
    StaticData &out;
    uint64_t at;
    /* of the data last asked for */
    OwnedArray<vir::RunAddress> addresses;
    bool has_panicked = false;
    /* its value has the address of a heap's block that is no constant's */
    bool has_lost = false;
    Type *destroyed =
        nullptr; /* its destructor would run, and is not `const` */
};

const vir::Function *run_function(void *context, uint32_t symbol)
{
    Run &run = *static_cast<Run *>(context);
    if (symbol == run.crate.panic_symbols[0] ||
        symbol == run.crate.panic_symbols[1]) {
        run.has_panicked = true;
        return nullptr;
    }
    if (run.crate.own_of_constants(symbol))
        return nullptr;
    Program &program = run.crate.program;
    Type *dropped = run.crate.dropped_by(symbol);
    Unmet missing;
    if (dropped && program.has_destructor(dropped) &&
        !program.is_constant_drop(dropped, Constness::Always, missing)) {
        run.destroyed = dropped;
        return nullptr;
    }
    symbol = run.crate.symbol_in_constant(symbol);
    run.crate.make_now(symbol);
    /* (it may use the CPU's instructions, which is known only now) */
    const Symbol own = run.crate.symbol_in_constant(symbol);
    if (own != symbol)
        run.crate.make_now(own);
    return run.crate.object.function(own);
}

bool run_data(void *context, uint32_t symbol, vir::RunData *out)
{
    Run &run = *static_cast<Run *>(context);
    cc::RawData data{};
    if (!run.crate.object.data(symbol, data)) {
        run.has_panicked = run.has_panicked || run.crate.is_open(symbol);
        return false;
    }
    run.addresses.clear();
    for (uint32_t i = 0; i < data.relocation_count; i++) {
        const cc::RawRelocation &r = data.relocations[i];
        run.addresses.push_back({.offset = r.offset,
                                 .symbol = r.reference,
                                 .addend = static_cast<uint64_t>(r.addend)});
    }
    *out = {.bytes = data.bytes,
            .size = data.size,
            .addresses = run.addresses.data(),
            .address_count = run.addresses.size()};
    return true;
}

uint64_t run_size(void *context, uint32_t symbol)
{
    return static_cast<Run *>(context)->crate.size_of_data(symbol);
}

std::string_view run_name(void *context, uint32_t symbol)
{
    const CrateLowering &crate = static_cast<Run *>(context)->crate;
    if (const Function *own = crate.own_of_constants(symbol)) {
        const Unit &unit = crate.program.unit;
        return {unit.text_of(own->name),
                static_cast<size_t>(unit.length_of(own->name))};
    }
    return crate.object.name(symbol);
}

bool run_finish(void *context, const vir::RunMemory &memory)
{
    Run &run = *static_cast<Run *>(context);
    return run.crate.finish_run(memory, run.type, run.at, run.out,
                                run.has_lost);
}

} // namespace

/* a run calls `in_constant` where the program calls f: core's
   const_eval_select */
void CrateLowering::has_other_in_constant(Type *f, Type *in_constant)
{
    const Symbol symbol = called_symbol(f);
    in_constant = TypeTable::known(in_constant);
    if (!in_constant->is(Type::Kind::Definition))
        return;
    while (others_in_constant.size() <= symbol)
        others_in_constant.push_back(nullptr);
    others_in_constant[symbol] = in_constant;
}

Symbol CrateLowering::symbol_in_constant(Symbol symbol)
{
    if (symbol < others_in_constant.size() && others_in_constant[symbol])
        return called_symbol(others_in_constant[symbol]);
    return symbol;
}

/* the function a run asks for, which waits to be made */
void CrateLowering::make_now(Symbol symbol)
{
    vir::ContextScope inner;
    for (Type *&slot : pending_drops) {
        Type *found = slot;
        if (found->drop_symbol != symbol)
            continue;
        slot = pending_drops[pending_drops.size() - 1];
        pending_drops.pop_back();
        make_drop(found);
        return;
    }
    for (OwnedArray<Type *> *waiting : {&pending, &pending_closures})
        for (size_t i = 0; i < waiting->size(); i++) {
            Type *found = (*waiting)[i];
            if (body_symbol(*found) != symbol)
                continue;
            for (size_t k = i + 1; k < waiting->size(); k++)
                (*waiting)[k - 1] = (*waiting)[k];
            waiting->pop_back();
            if (found->is(Type::Kind::Closure)) {
                make_closure(found);
                return;
            }
            if (found->function->is_being_made) {
                program.unit.unsupported(
                    found->function->at,
                    "a function run at compile time for its own body");
                return;
            }
            Checker other(program);
            make(found, other);
            return;
        }
}

static uint64_t number_at(const uint8_t *bytes, uint64_t at, uint64_t size)
{
    uint64_t value = 0;
    memcpy(&value, bytes + at, size);
    return value;
}

/* which variant the enum t at `at` of data is; their count: none */
static uint32_t variant_of(const Type &t, const Layout &layout, uint64_t at,
                           const uint8_t *data)
{
    if (layout.is_single)
        return layout.largest;
    if (layout.is_tagless) {
        const uint64_t size = codegen::gen::scalar_size(layout.tag.scalar);
        uint64_t value = number_at(data, at + layout.tag.offset, size);
        if (layout.tag.is_wide)
            value |= number_at(data, at + layout.tag.offset + size, size);
        return layout.variant_at(value);
    }
    if (t.adt->has_wide_tag) {
        constexpr uint64_t word = 8;
        const auto high =
            static_cast<common::UInt128>(number_at(data, at + word, word));
        const common::UInt128 bits = high << 64 | number_at(data, at, word);
        for (const Variant &v : t.adt->variants)
            if (v.bits == bits)
                return v.index;
        return t.adt->variants.count;
    }
    const uint64_t size = codegen::gen::scalar_size(layout.own_tag);
    constexpr uint32_t bits_per_byte = 8;
    uint64_t mask = UINT64_MAX;
    if (size < sizeof mask)
        mask = (uint64_t{1} << (bits_per_byte * size)) - 1;
    const uint64_t tag = number_at(data, at, size);
    for (const Variant &v : t.adt->variants)
        if ((static_cast<uint64_t>(v.value) & mask) == tag)
            return v.index;
    return t.adt->variants.count;
}

/* ... of a constant's data, whose addresses are 0 among its bytes */
uint32_t CrateLowering::variant_in(Type *t, uint64_t at,
                                   const cc::RawData &data)
{
    const Layout &layout = program.layout_of(t);
    for (uint32_t i = 0; layout.is_tagless && i < data.relocation_count; i++)
        if (data.relocations[i].offset == at + layout.tag.offset)
            return layout.largest;
    return variant_of(*t, layout, at, data.bytes);
}

uint32_t CrateLowering::noted_place(Location at)
{
    if (noted_places.empty() || noted_places.back().at != at.at ||
        noted_places.back().expansion != at.expansion)
        noted_places.push_back(at);
    return noted_places.size();
}

const Function *CrateLowering::own_of_constants(Symbol symbol) const
{
    if (symbol < own_in_constant.size() && own_in_constant[symbol])
        return own_in_constant[symbol]->function;
    return nullptr;
}

/* (what is in it no type says: a word that is an address of the run's is
   one) */
Symbol CrateLowering::keep_block(const vir::RunMemory &memory, uint64_t address,
                                 const vir::RunPlace &place, uint32_t depth)
{
    constexpr uint32_t deepest = 100;
    while (kept_blocks.size() <= place.symbol)
        kept_blocks.push_back(0);
    if (kept_blocks[place.symbol])
        return kept_blocks[place.symbol];
    StaticData data;
    data.bytes.resize(place.size);
    if (depth > deepest ||
        !memory.copy(memory.run, address, place.size, data.bytes.data()))
        return 0;
    for (uint64_t at = 0; at + 8 <= place.size; at += 8) {
        vir::RunPlace to =
            memory.place(memory.run, number_at(data.bytes.data(), at, 8));
        if (to.kind == vir::RunPlace::Kind::None)
            continue;
        if (to.kind == vir::RunPlace::Kind::Heap) {
            const uint64_t start =
                number_at(data.bytes.data(), at, 8) - to.offset;
            to.symbol = keep_block(memory, start, to, depth + 1);
        } else if (to.kind != vir::RunPlace::Kind::Symbol) {
            is_block_lost = to.kind == vir::RunPlace::Kind::Lost;
            return 0;
        }
        if (!to.symbol)
            return 0;
        write_bytes(data, at, 0, 8);
        data.addresses.push_back({.offset = static_cast<uint32_t>(at),
                                  .reference = to.symbol,
                                  .addend = static_cast<int64_t>(to.offset),
                                  .size = 8,
                                  .image_relative = false});
    }
    kept_blocks[place.symbol] = constant_data(data, place.align, false);
    return kept_blocks[place.symbol];
}

/* the address at `at` of out, of a run's memory: what it points to, a `to`, is
   made a constant's data (what rustc calls interning); false: that cannot be */
bool CrateLowering::keep_address(const vir::RunMemory &memory, const Type &t,
                                 uint64_t at, StaticData &out, uint32_t depth)
{
    const uint64_t address = number_at(out.bytes.data(), at, 8);
    vir::RunPlace place = memory.place(memory.run, address);
    if (place.kind == vir::RunPlace::Kind::None)
        return true;
    if (place.kind == vir::RunPlace::Kind::Lost) {
        is_block_lost = true;
        return false;
    }
    if (place.kind == vir::RunPlace::Kind::Heap) {
        place.symbol = keep_block(memory, address - place.offset, place, depth);
        if (!place.symbol)
            return false;
    } else if (place.kind != vir::RunPlace::Kind::Symbol) {
        Type *to = t.element;
        /* (what is in front of a slice or an object is not made data yet) */
        if (to->is(Type::Kind::Adt) && program.unsized_tail(to))
            return false;
        const Layout &layout = program.layout_of(to);
        uint64_t size = layout.size;
        uint32_t align = std::max(layout.align, 1u);
        if (to->is(Type::Kind::Str)) {
            size = number_at(out.bytes.data(), at + 8, 8);
        } else if (to->is(Type::Kind::Slice)) {
            const Layout &element = program.layout_of(to->element);
            align = std::max(element.align, 1u);
            size = element.size * number_at(out.bytes.data(), at + 8, 8);
            to = program.types.array(to->element,
                                     number_at(out.bytes.data(), at + 8, 8));
        }
        /* (one of nothing may be behind the last element) */
        if (!size) {
            write_bytes(out, at, align, 8);
            return true;
        }
        if (place.kind == vir::RunPlace::Kind::Gone)
            return false;
        /* (a pointer may be used for what is beside a `to`) */
        const bool is_whole = !place.offset && place.size == size;
        if ((t.is_mutable && !out.is_static) ||
            size > place.size - place.offset ||
            (!t.is(Type::Kind::Reference) && !is_whole))
            return false;
        /* (two references to one place are equal) */
        place.offset = 0;
        for (size_t i = interned.size(); i > 0 && !place.symbol; i--)
            if (interned[i - 1].address == address &&
                interned[i - 1].type == to && interned[i - 1].size == size)
                place.symbol = interned[i - 1].symbol;
        if (!place.symbol) {
            StaticData data;
            data.is_static = out.is_static;
            data.bytes.resize(size);
            if (!memory.copy(memory.run, address, size, data.bytes.data()) ||
                !keep(memory, to, 0, data, depth + 1))
                return false;
            place.symbol = constant_data(data, align,
                                         t.is_mutable || program.has_cell(to));
            interned.push_back({.address = address,
                                .type = to,
                                .size = size,
                                .symbol = place.symbol});
        }
    }
    write_bytes(out, at, 0, 8);
    out.addresses.push_back({.offset = static_cast<uint32_t>(at),
                             .reference = place.symbol,
                             .addend = static_cast<int64_t>(place.offset),
                             .size = 8,
                             .image_relative = false});
    return true;
}

/* the t at `at` of out is a run's result, or what that points to: the
   addresses in it become symbols' */
bool CrateLowering::keep(const vir::RunMemory &memory, Type *t, uint64_t at,
                         StaticData &out, uint32_t depth)
{
    constexpr uint32_t deepest = 1000;
    const Layout &layout = program.layout_of(t);
    if (depth > deepest)
        return false;
    if (!layout.size)
        return true;
    bool is_kept = true;
    switch (t->kind) {
    case Type::Kind::Reference:
    case Type::Kind::Pointer:
    case Type::Kind::Function: {
        const Type *tail = nullptr;
        if (!t->is(Type::Kind::Function))
            tail = program.unsized_tail(t->element);
        if (!tail || !tail->is(Type::Kind::Object))
            return keep_address(memory, *t, at, out, depth);
        /* (what it points to, of a type that only its table knows, is not made
           data) */
        const Type &table =
            *program.types.pointer(program.types.unit_type, false);
        return memory.place(memory.run, number_at(out.bytes.data(), at, 8))
                       .kind != vir::RunPlace::Kind::Frame &&
               keep_address(memory, table, at, out, depth) &&
               keep_address(memory, table, at + 8, out, depth);
    }
    case Type::Kind::Array: {
        /* (an array of numbers may be long) */
        if (form_of(t->element) == Form::Scalar &&
            scalar_of(*t->element) != Scalar::Ptr)
            return true;
        const uint64_t stride = program.layout_of(t->element).size;
        for (uint64_t i = 0; i < t->length && is_kept; i++)
            is_kept = keep(memory, t->element, at + i * stride, out, depth + 1);
        return is_kept;
    }
    case Type::Kind::Tuple:
    case Type::Kind::Closure:
    case Type::Kind::Adt:
        break;
    default:
        return true;
    }
    if (form_of(t) != Form::Memory)
        return true;
    uint32_t variant = 0;
    if (t->is(Type::Kind::Adt) && t->adt->is_enum) {
        variant = variant_of(*t, layout, at, out.bytes.data());
        if (variant == t->adt->variants.count)
            return false;
    }
    if (t->is(Type::Kind::Adt) && t->adt->is_union) {
        /* (which field it is nothing says: a word that is an address of the
           run's is one) */
        uint32_t with_bytes = 0;
        for (const FieldLayout &f : layout.variants[0])
            with_bytes +=
                static_cast<uint32_t>(program.layout_of(f.type).size != 0);
        const Type &word =
            *program.types.pointer(program.types.unit_type, false);
        for (uint64_t offset = 0;
             with_bytes > 1 && is_kept && offset + 8 <= layout.size;
             offset += 8)
            is_kept = memory.place(memory.run,
                                   number_at(out.bytes.data(), at + offset, 8))
                              .kind != vir::RunPlace::Kind::Frame &&
                      keep_address(memory, word, at + offset, out, depth);
        if (!is_kept)
            return false;
        if (with_bytes > 1)
            return true;
    }
    for (const FieldLayout &f : layout.variants[variant])
        is_kept =
            is_kept && keep(memory, f.type, at + f.offset, out, depth + 1);
    return is_kept;
}

bool CrateLowering::finish_run(const vir::RunMemory &memory, Type *t,
                               uint64_t at, StaticData &out, bool &has_lost)
{
    interned.clear();
    kept_blocks.clear();
    is_block_lost = false;
    const bool is_kept = keep(memory, t, at, out, 0);
    has_lost = is_block_lost;
    return is_kept;
}

uint64_t CrateLowering::size_of_data(Symbol symbol)
{
    cc::RawData data{};
    if (object.data(symbol, data))
        return data.size;
    /* (one of zeros has no data, only a size) */
    for (const Constant *c : program.unit.constants)
        if (c->is_static && symbol && c->symbol == symbol)
            return program.layout_of(c->type).size;
    return 0;
}

/* symbol is a static's whose value is being made */
bool CrateLowering::is_open(Symbol symbol) const
{
    bool found = false;
    for (const Constant *c : open_statics)
        found = found || c->symbol == symbol;
    return found;
}

/* the value of e, or if that is null what `called` returns, into out */
Evaluation CrateLowering::run(Expression *e, Type *called, Type *t,
                              StaticData &out, uint64_t at)
{
    Unit &unit = program.unit;
    const uint32_t errors = unit.failures();
    const uint64_t size = program.layout_of(t).size;
    Run run{.crate = *this, .type = t, .out = out, .at = at, .addresses = {}};
    vir::Unit kept{};
    vir::unit_init(&kept);
    {
        vir::ContextScope inner;
        Signature signature;
        signature.parameter(Scalar::Ptr);
        vir::Function built{};
        FunctionBuilder b(&built, object.target(), 0, signature,
                          object.is_windows());
        /* (a number of its own: it has no symbol) */
        FunctionLowering lowering(*this, called, b);
        lowering.run_constant(e, called, t, out.may_fail);
        if (!b.finish())
            VBUG("a constant's function could not be built");
        vir::function_save(&kept, &built, 0);
    }
    Location where{};
    if (e)
        where = e->at;
    else
        where = called->function->at;
    /* (a second or so of the interpreter's, and what is stopped at all) */
    constexpr uint64_t long_run = 20'000'000, longest_run = 2'000'000'000;
    uint64_t most_steps = longest_run;
    if (!unit.is_in_core(where) && !unit.is_of_library(where) &&
        unit.level_of(Lint::LongRunningConstant, where) >= LintLevel::Deny)
        most_steps = long_run;
    const vir::RunHost host{.context = &run,
                            .function = run_function,
                            .data = run_data,
                            .size = run_size,
                            .name = run_name,
                            .finish = run_finish};
    vir::RunReport report{};
    if (unit.failures() == errors)
        report = vir::run_program(&kept.functions[0], host, most_steps,
                                  out.bytes.data() + at, size);
    vir::unit_free(&kept);
    /* (reported: whatever the value, nothing is written) */
    if (unit.failures() != errors)
        return Evaluation::Done;
    if (report.status == vir::RunStatus::Timeout) {
        unit.error(where, nullptr, "constant evaluation is taking a long time");
        return Evaluation::Done;
    }
    if (run.destroyed) {
        if (out.may_fail)
            return Evaluation::NotConstant;
        refuse_destructor(run.destroyed, where);
        return Evaluation::Done;
    }
    if (run.has_lost && !out.may_fail) {
        unit.error(where, nullptr,
                   "encountered `const_allocate` pointer in final value that "
                   "was not made global");
        return Evaluation::Done;
    }
    if (run.has_panicked || run.has_lost ||
        report.status == vir::RunStatus::Ub) {
        uint32_t place = report.stopped_at[0];
        if (!e)
            place = report.stopped_at[1];
        program.failed_at = {};
        if (place && !run.has_lost)
            program.failed_at = noted_places[place - 1];
        return Evaluation::Overflow;
    }
    if (report.status != vir::RunStatus::Ok)
        return Evaluation::NotConstant;
    return Evaluation::Done;
}

Bits number_of(const uint8_t *bytes, size_t size)
{
    constexpr uint32_t bits_per_byte = 8;
    Bits made = 0;
    for (size_t i = 0; i < size; i++)
        made |= Bits{bytes[i]} << (bits_per_byte * i);
    return made;
}

/* the number a constant's data are; 0 if it was not made, which is reported */
Bits CrateLowering::number_in(Symbol constant) const
{
    cc::RawData data{};
    if (!constant || !object.data(constant, data))
        return 0;
    return number_of(data.bytes, data.size);
}

/* the elements of an array or a slice */
Pattern *CrateLowering::elements_in(Type *t, uint64_t count, uint64_t at,
                                    const cc::RawData &data, Location where)
{
    const uint64_t stride = program.layout_of(t->element).size;
    OwnedArray<FieldPattern> fields;
    for (uint64_t i = 0; i < count; i++) {
        Pattern *part = pattern_in(t->element, at + i * stride, data, where);
        if (!part)
            return nullptr;
        fields.push_back({.position = static_cast<uint32_t>(i),
                          .at = where,
                          .pattern = part});
    }
    auto *made = program.unit.pool.make<Pattern>();
    made->kind = Pattern::Kind::Slice;
    made->at = where;
    made->type = t;
    made->fields = program.unit.pool.list(fields);
    return made;
}

bool CrateLowering::lead(Type *to, uint64_t at, const cc::RawData &data,
                         Referred &out)
{
    constexpr uint32_t pointer_size = 8;
    if (to->is(Type::Kind::Object))
        return false;
    const bool is_text = to->is(Type::Kind::Str);
    if (is_text || to->is(Type::Kind::Slice))
        out.count = static_cast<uint64_t>(
            number_of(data.bytes + at + pointer_size, pointer_size));
    /* (one to what has no bytes has no symbol) */
    for (uint32_t i = 0; i < data.relocation_count; i++) {
        const cc::RawRelocation &r = data.relocations[i];
        if (r.offset != at)
            continue;
        if (!object.data(r.reference, out.data))
            return false;
        out.start = static_cast<uint64_t>(r.addend);
    }
    uint64_t size = out.count;
    if (to->is(Type::Kind::Slice))
        size *= program.layout_of(to->element).size;
    else if (!is_text)
        size = program.layout_of(to).size;
    return !size || out.start + size <= out.data.size;
}

/* what a reference to a value that is not changed leads to */
Pattern *CrateLowering::referred_in(Type *t, uint64_t at,
                                    const cc::RawData &data, Location where)
{
    Type *to = t->element;
    Referred led;
    if (!lead(to, at, data, led))
        return nullptr;
    Unit &unit = program.unit;
    auto *made = unit.pool.make<Pattern>();
    made->at = where;
    made->type = t;
    if (to->is(Type::Kind::Str)) {
        OwnedArray<uint8_t> text;
        for (uint64_t i = 0; i < led.count; i++)
            text.push_back(led.data.bytes[led.start + i]);
        made->kind = Pattern::Kind::Literal;
        made->first = unit.pool.make<Expression>();
        made->first->kind = Expression::Kind::String;
        made->first->at = where;
        made->first->type = t;
        made->first->text = unit.pool.list(text);
        return made;
    }
    made->kind = Pattern::Kind::Reference;
    if (to->is(Type::Kind::Slice))
        made->element = elements_in(to, led.count, led.start, led.data, where);
    else
        made->element = pattern_in(to, led.start, led.data, where);
    if (!made->element)
        return nullptr;
    return made;
}

Type *CrateLowering::part_in(Type *t, uint64_t at, const cc::RawData &data)
{
    const Layout &layout = program.layout_of(t);
    if (is_number(*t))
        return program.types.constant(
            t, integer_wrapped(number_of(data.bytes + at, layout.size), *t));
    OwnedArray<Type *> parts;
    uint64_t number = 0;
    const cc::RawData *in = &data;
    Referred led;
    Type *element = t->element;
    if (t->is(Type::Kind::Reference)) {
        if (!lead(element, at, data, led))
            return nullptr;
        in = &led.data;
        at = led.start;
        number = led.count;
        if (element->is(Type::Kind::Str)) {
            element = program.types.u8;
        } else if (element->is(Type::Kind::Slice)) {
            element = element->element;
        } else {
            Type *one = part_in(element, at, *in);
            if (!one)
                return nullptr;
            return program.types.constant_of_parts(t, 1,
                                                   {.items = &one, .count = 1});
        }
    } else if (t->is(Type::Kind::Array)) {
        number = t->length;
    } else if (t->is(Type::Kind::Tuple) ||
               (t->is(Type::Kind::Adt) && !t->adt->is_union)) {
        if (t->is(Type::Kind::Adt) && t->adt->is_enum && layout.size)
            number = variant_in(t, at, data);
        if (number >= layout.variants.count)
            return nullptr;
        for (const FieldLayout &f :
             layout.variants[static_cast<uint32_t>(number)]) {
            Type *part = part_in(f.type, at + f.offset, data);
            if (!part)
                return nullptr;
            parts.push_back(part);
        }
        return program.types.constant_of_parts(
            t, number, {.items = parts.data(), .count = parts.size()});
    } else {
        return nullptr;
    }
    const uint64_t stride = program.layout_of(element).size;
    for (uint64_t i = 0; i < number; i++) {
        Type *part = part_in(element, at + i * stride, *in);
        if (!part)
            return nullptr;
        parts.push_back(part);
    }
    return program.types.constant_of_parts(
        t, number, {.items = parts.data(), .count = parts.size()});
}

/* (reference.patterns.const.structural-equality): its `==` is derived, so it
   compares as a pattern does */
bool CrateLowering::is_structural(Type *t)
{
    if (t->adt->derives & derive::PartialEq)
        return true;
    const Trait *said = program.lang_trait("structural_peq");
    return said && program.satisfies(program.standard_ref(*said, t), false) ==
                       Match::One;
}

void CrateLowering::not_structural(Type *t, Location where)
{
    Spelled spelled(program.types, t);
    program.unit.error(where, nullptr,
                       "constant of non-structural type `%s` in a pattern",
                       spelled.c_str());
}

bool is_nan(Bits bits, uint32_t width)
{
    Bits infinity = 0x7ff0000000000000;
    if (width == 32)
        infinity = 0x7f800000;
    if (width == 16)
        infinity = 0x7c00;
    if (width == Type::wide_bits)
        infinity = Bits{0x7fff} << 112;
    const Bits sign = Bits{1} << (width - 1);
    return (bits & ~sign) > infinity;
}

Pattern *CrateLowering::pattern_in(Type *t, uint64_t at,
                                   const cc::RawData &data, Location where)
{
    VCHECK(at + program.layout_of(t).size <= data.size);
    if (t->is(Type::Kind::Array))
        return elements_in(t, t->length, at, data, where);
    if (t->is(Type::Kind::Reference))
        return referred_in(t, at, data, where);
    Unit &unit = program.unit;
    const Layout &layout = program.layout_of(t);
    auto *made = unit.pool.make<Pattern>();
    made->at = where;
    made->type = t;
    if (t->is(Type::Kind::Integer) || t->is(Type::Kind::Bool) ||
        t->is(Type::Kind::Character) || t->is(Type::Kind::Float)) {
        const Bits bits = number_of(data.bytes + at, layout.size);
        made->kind = Pattern::Kind::Literal;
        if (t->is(Type::Kind::Float) && is_nan(bits, t->bits)) {
            unit.error(where, nullptr, "cannot use NaN in patterns");
            return nullptr;
        }
        if (!t->is(Type::Kind::Float)) {
            made->low = made->high = integer_wrapped(bits, *t);
            return made;
        }
        auto *value = unit.pool.make<Expression>();
        value->kind = Expression::Kind::Float;
        value->at = where;
        value->type = t;
        value->single = std::bit_cast<float>(static_cast<uint32_t>(bits));
        value->floating = double{value->single};
        value->value = bits;
        if (t->is_half())
            value->floating = of_half(static_cast<uint16_t>(bits));
        else if (t->bits != 32)
            value->floating =
                std::bit_cast<double>(static_cast<uint64_t>(bits));
        made->first = value;
        return made;
    }
    if (t->is(Type::Kind::Pointer) && layout.size == sizeof(uint64_t)) {
        /* (1 as *mut T; the address of something is not known yet) */
        for (uint32_t i = 0; i < data.relocation_count; i++)
            if (data.relocations[i].offset == at)
                return nullptr;
        made->kind = Pattern::Kind::Literal;
        made->low = made->high = number_of(data.bytes + at, layout.size);
        return made;
    }
    uint32_t variant = 0;
    if (t->is(Type::Kind::Tuple)) {
        made->kind = Pattern::Kind::Tuple;
    } else if (t->is(Type::Kind::Adt) && !t->adt->is_union) {
        made->kind = Pattern::Kind::Struct;
        if (!is_structural(t)) {
            not_structural(t, where);
            return nullptr;
        }
        /* (one without bytes has one variant or none) */
        if (t->adt->is_enum && layout.size)
            variant = variant_in(t, at, data);
        if (variant >= t->adt->variants.count)
            return nullptr;
        made->variant = &t->adt->variants[variant];
    } else {
        return nullptr;
    }
    OwnedArray<FieldPattern> fields;
    const List<FieldLayout> &parts = layout.variants[variant];
    for (uint32_t i = 0; i < parts.count; i++) {
        Pattern *part =
            pattern_in(parts[i].type, at + parts[i].offset, data, where);
        if (!part)
            return nullptr;
        fields.push_back({.position = i, .at = where, .pattern = part});
    }
    made->fields = unit.pool.list(fields);
    return made;
}

Evaluation CrateLowering::run_scalar(Expression *e, Type *called, Type *t,
                                     Bits &bits)
{
    StaticData data;
    data.bytes.resize(program.layout_of(t).size);
    const Evaluation done = run(e, called, t, data, 0);
    bits = number_of(data.bytes.data(), data.bytes.size());
    bits = integer_wrapped(bits, *t);
    return done;
}

/* c has a value, whether anything uses it or not */
void CrateLowering::evaluate(Constant &c)
{
    Bits bits = 0;
    const uint32_t errors = program.unit.failures();
    Evaluation done = program.evaluate_constant(c, bits);
    if (done == Evaluation::NotConstant && !c.is_static)
        constant_symbol(c);
    if (done == Evaluation::Overflow && program.unit.failures() == errors)
        program.unit.error(program.failure_place(c.value->at), "E0080",
                           "evaluation of constant value failed");
}

/* what the state of a check or an evaluation is while another is made */
class Program::Suspended
{
  public:
    explicit Suspended(Program &of)
        : program(of), scope(of.scope), projections(std::move(of.projections)),
          open_constants(std::move(of.open_constants)), depth(of.depth),
          uses_parameter(of.uses_parameter),
          /* (a value is what it is, whatever another crate may have one day) */
          coherent_in(std::exchange(of.coherent_in, nullptr)),
          question_depth(std::exchange(of.question_depth, 0)),
          matching(std::exchange(of.matching, 0)),
          takes_concrete(std::exchange(of.takes_concrete, false)),
          prefers_single(std::exchange(of.prefers_single, false)),
          names_missing(std::exchange(of.names_missing, false)),
          converted_bound(std::exchange(of.converted_bound, nullptr))
    {
        program.scope = nullptr;
        program.depth = 0;
    }
    ~Suspended()
    {
        program.scope = scope;
        program.projections = std::move(projections);
        program.open_constants = std::move(open_constants);
        program.depth = depth;
        program.uses_parameter = uses_parameter;
        program.coherent_in = coherent_in;
        program.question_depth = question_depth;
        program.matching = matching;
        program.takes_concrete = takes_concrete;
        program.prefers_single = prefers_single;
        program.names_missing = names_missing;
        program.converted_bound = converted_bound;
    }
    Suspended(const Suspended &) = delete;
    Suspended &operator=(const Suspended &) = delete;

  private:
    Program &program;
    GenericScope *scope;
    OwnedArray<Projection> projections;
    OwnedArray<OpenConstant> open_constants;
    uint32_t depth;
    bool uses_parameter;
    const Module *coherent_in;
    uint32_t question_depth, matching;
    bool takes_concrete, prefers_single, names_missing;
    const ConvertedBound *converted_bound;
};

bool is_number(const Type &t)
{
    return t.is(Type::Kind::Integer) || t.is(Type::Kind::Bool) ||
           t.is(Type::Kind::Character);
}

Evaluation Program::evaluate_constant(Constant &c, Bits &bits)
{
    if (c.is_static || !c.value)
        return Evaluation::NotConstant;
    Type *type = constant_type(c);
    if (c.is_evaluating) {
        unit.error(c.at, "E0391", "cycle detected when evaluating `%.*s`",
                   unit.length_of(c.name), unit.text_of(c.name));
        return Evaluation::Done;
    }
    if (!c.is_evaluated) {
        c.is_evaluating = true;
        Evaluation done = evaluate(*c.value, type, environment_of(c), c.bits);
        if (done == Evaluation::NotConstant && is_number(*type) && lowering) {
            const Suspended suspended(*this);
            done = Evaluation::Done;
            if (lowering->ready(c))
                done = lowering->run_scalar(c.value, nullptr, type, c.bits);
        }
        c.evaluation = done;
        c.is_evaluated = true;
        c.is_evaluating = false;
    }
    bits = c.bits;
    return c.evaluation;
}

Pattern *Program::constant_pattern(Constant *c, Type *definition, Type *t,
                                   Location at)
{
    if (!lowering)
        return nullptr;
    const Suspended suspended(*this);
    Symbol symbol = 0;
    if (c)
        symbol = lowering->constant_symbol(*c);
    else if (Type *own = implementation_of(definition))
        symbol = lowering->associated_symbol(own, t);
    cc::RawData data{};
    if (layout_of(t).size && (!symbol || !lowering->object.data(symbol, data)))
        return nullptr;
    const uint32_t errors = unit.failures();
    Pattern *made = lowering->pattern_in(t, 0, data, at);
    if (made && unit.failures() == errors &&
        satisfies(standard_ref(*equal_trait, t), false) != Match::One)
        lowering->not_structural(t, at);
    return made;
}

Evaluation Program::evaluate_call(Type *definition, Type *type, Bits &bits)
{
    if (!is_number(*type) || !lowering)
        return Evaluation::NotConstant;
    const Suspended suspended(*this);
    return lowering->run_scalar(nullptr, definition, type, bits);
}

Evaluation Program::run_associated(Type *own, Type *type, Bits &bits)
{
    if (!is_number(*type) || !lowering)
        return Evaluation::NotConstant;
    const Suspended suspended(*this);
    bits = integer_wrapped(
        lowering->number_in(lowering->associated_symbol(own, type)), *type);
    return Evaluation::Done;
}

Type *Program::constant_of_parts(Expression &e, Type *of, const Environment &in)
{
    if (!lowering) {
        unit.unsupported(e.at, "this expression as a type's constant");
        return nullptr;
    }
    const uint32_t errors = unit.failures();
    Type *made = nullptr;
    bool is_generic = false;
    {
        const Suspended suspended(*this);
        uses_parameter = false;
        auto *c = unit.pool.make<Constant>();
        c->name = unit.intern("{constant}");
        c->at = e.at;
        c->module = in.module;
        c->value = &e;
        c->type = of;
        Checker other(*this);
        const bool is_good = other.check_value(*c, in);
        is_generic = uses_parameter;
        /* (what of's parameters are may be known by e only) */
        of = types.resolve(of, true);
        if (is_good && !is_generic && !of->has_unknown) {
            const Symbol symbol = lowering->evaluated(e, of);
            cc::RawData data{};
            if (unit.failures() == errors &&
                (!layout_of(of).size ||
                 (symbol && lowering->object.data(symbol, data))))
                made = lowering->part_in(of, 0, data);
            if (made && !made->value_symbol)
                made->value_symbol = symbol;
        }
    }
    if (is_generic && unit.failures() == errors)
        unit.error(e.at, nullptr,
                   "generic parameters may not be used in const operations");
    else if (!made && unit.failures() == errors)
        unit.unsupported(e.at, "this expression as a type's constant");
    return made;
}

Evaluation Program::evaluate_whole(Expression &e, Type *type,
                                   const Environment &in, Bits &bits)
{
    const Evaluation done = evaluate(e, type, in, bits);
    if (done != Evaluation::NotConstant || uses_parameter ||
        !is_number(*type) || !lowering)
        return done;
    const Suspended suspended(*this);
    auto *c = unit.pool.make<Constant>();
    c->name = unit.intern("{constant}");
    c->at = e.at;
    c->module = in.module;
    c->value = &e;
    c->type = type;
    Checker other(*this);
    if (!other.check_value(*c, in))
        return Evaluation::Done;
    return lowering->run_scalar(&e, nullptr, type, bits);
}

} // namespace rust

} // extern "C++"
