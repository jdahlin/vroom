/*
 * back-end.cpp: BackEnd over the C front end's symbol table, the code
 * generator's unit today (frontend/cplusplus/c/ast-builder.h).  No C AST node is made:
 * a function's body is VIR, a variable's value bytes.
 */
module;

#include "common/hack-rank.h"
#include <atomic>
#include <stdio.h>
#include <stdlib.h>
#include <algorithm>
#include <array>
#include <bit>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <string_view>

module cplusplus;

import :internal;
import :lower;

extern "C++" {

namespace cplusplus::sema
{

/* (of the targets, Windows x64 is the same code generator as x86-64
   Linux's) */
vir::Target BackEnd::target() const
{
    switch (cc::ast_builder_options(&unit)->target) {
    case pp::PpLinuxX8664:
    case pp::PpWin64:
        return vir::Target::X8664linux;
    case pp::PpDarwin:
        return vir::Target::A64Darwin;
    case pp::PpWinArm64:
        return vir::Target::A64Windows;
    case pp::PpWasm32:
        return vir::Target::Wasm32;
    case pp::PpWasm64:
        return vir::Target::Wasm64;
    default:
        return vir::Target::A64Linux;
    }
}

bool BackEnd::rtti() const
{
    return cc::ast_builder_options(&unit)->rtti != 0;
}

bool BackEnd::exceptions() const
{
    return cc::ast_builder_exceptions_enabled(&unit);
}

bool BackEnd::exceptions_are_ignored() const
{
    const auto *options = cc::ast_builder_options(&unit);
    return options->no_exceptions || options->ignore_exceptions;
}

bool BackEnd::instruments_functions() const
{
    return cc::ast_builder_options(&unit)->instrument != 0;
}

bool BackEnd::zeroes_variables() const
{
    return cc::ast_builder_options(&unit)->autozero != 0;
}

bool BackEnd::checks_array_bounds() const
{
    return cc::ast_builder_options(&unit)->trap_array_bounds != 0;
}

int BackEnd::strict_flexible_arrays() const
{
    return cc::ast_builder_options(&unit)->strict_flex_arrays;
}

bool BackEnd::signed_wraps() const
{
    return cc::ast_builder_options(&unit)->wrapv != 0;
}

bool BackEnd::aligns_accesses() const
{
    return cc::ast_builder_options(&unit)->strict_align != 0;
}

BackEnd::ExceptionSymbols BackEnd::exception_symbols()
{
    HackLock hack;
    cc::ast_builder_exceptions_ready(&unit, true);
    uint32_t personality = 0;
    uint32_t begin_catch = 0;
    uint32_t terminate = 0;
    cc::ast_builder_exception_symbols(&unit, &personality, &begin_catch,
                                      &terminate);
    return {.personality = Symbol(personality),
            .begin_catch = Symbol(begin_catch),
            .terminate = Symbol(terminate)};
}

bool BackEnd::windows() const
{
    return pp::target_is_windows(cc::ast_builder_options(&unit)->target);
}

bool BackEnd::microsoft_convention() const
{
    return cc::ast_builder_options(&unit)->target == pp::PpWin64;
}

bool BackEnd::thread_runtime() const
{
    int target = cc::ast_builder_options(&unit)->target;
    return !pp::target_is_windows(target);
}

bool BackEnd::hides_thread_objects() const
{
    return cc::ast_builder_options(&unit)->target == pp::PpDarwin;
}

const char *BackEnd::thread_exit_function() const
{
    if (hides_thread_objects())
        return "_tlv_atexit";
    return "__cxa_thread_atexit";
}

void BackEnd::thread_wrapper(Symbol function)
{
    HackLock hack;
    if (hides_thread_objects())
        cc::ast_builder_symbol_preserve(&unit, function.reference(),
                                        AstPreserve::Thread);
}

/* a defined symbol's storage and flags: global, or local to the object */
static void linkage_flags_of(bool internal, cc::AstStorageClass &storage,
                             uint32_t &flags)
{
    storage = cc::AstStorageClass::None;
    flags = cc::AstSymbolFlagGlobal | cc::AstSymbolFlagDefined;
    if (!internal)
        return;
    storage = cc::AstStorageClass::Static;
    flags = cc::AstSymbolFlagDefined;
}

static void object_linkage(ObjectLinkage linkage, cc::AstStorageClass &storage,
                           uint32_t &flags)
{
    bool internal = linkage == ObjectLinkage::Internal ||
                    linkage == ObjectLinkage::InternalThread;
    linkage_flags_of(internal, storage, flags);
    if (is_per_thread(linkage))
        flags |= cc::AstSymbolFlagThread;
    if (is_vague(linkage))
        flags |= cc::AstSymbolFlagLinkonce | cc::AstSymbolFlagWeak |
                 cc::AstSymbolFlagComdat;
    if (linkage == ObjectLinkage::Instantiated ||
        linkage == ObjectLinkage::InstantiatedThread)
        flags |= cc::AstSymbolFlagWeak | cc::AstSymbolFlagComdat;
}

/* VIR has the signature.  From a function's C type the CPUs' lowerings read
   one thing, whether its result is a 32-bit integer, whose register's upper
   half nobody may read: `void` says no (returns_int32 says yes) */
static cc::AstQualifiedType untold_function_type(cc::Unit &unit)
{
    return cc::ast_builder_type_function(
        &unit, cc::ast_builder_type_basic(cc::AstTypeKind::Void));
}

void BackEnd::returns_int32(Symbol function)
{
    HackLock hack;
    cc::ast_builder_symbol_retype(
        &unit, function.reference(),
        cc::ast_builder_type_function(
            &unit, cc::ast_builder_type_basic(cc::AstTypeKind::Int)));
}

BackEnd::VectorRegisters BackEnd::vector_registers(Symbol function)
{
    uint32_t s = function.reference();
    return {.bytes = cc::ast_builder_vector_bytes(&unit, s),
            .integer_bytes = cc::ast_builder_integer_vector_bytes(&unit, s),
            .byte_shuffle = cc::ast_builder_has_byte_shuffle(&unit, s),
            .is_wasm = cc::ast_builder_has_wasm_feature(
                &unit, ::wasm::FeatureSimd128)};
}

uint32_t BackEnd::constant_words(const uint32_t *words, uint32_t count)
{
    HackLock hack;
    ConstantWords made{.count = count};
    std::copy_n(words, count, made.words.begin());
    for (const ConstantWords &v : constant_vectors)
        if (v.count == count && v.words == made.words)
            return v.symbol;
    cc::AstQualifiedType type = cc::ast_builder_type_array(
        &unit,
        cc::ast_builder_type_qualified(
            &unit, cc::ast_builder_type_basic(cc::AstTypeKind::UnsignedInt),
            cc::AstQualifierConst),
        count, true);
    OwnedBuffer name;
    print(name.get(), ".L__vector.", constant_vectors.size() + 1);
    made.symbol = cc::ast_builder_symbol(&unit, cc::AstSymbolKind::Variable,
                                         name.data(), name.size(), type,
                                         cc::AstStorageClass::Static, 0, 0);
    std::array<uint8_t, sizeof made.words> bytes{};
    for (uint32_t i = 0; i < count * 4; i++)
        bytes[i] = static_cast<uint8_t>(words[i / 4] >> (8 * (i % 4)));
    cc::ast_builder_toplevel(&unit, made.symbol);
    cc::ast_builder_symbol_align(&unit, made.symbol, 64);
    cc::ast_builder_symbol_raw_data(&unit, made.symbol, bytes.data(),
                                    count * 4);
    cc::ast_builder_symbol_flags_add(&unit, made.symbol,
                                     cc::AstSymbolFlagDefined |
                                         cc::AstSymbolFlagUsed |
                                         cc::AstSymbolFlagAddressTaken);
    constant_vectors.append(made);
    return made.symbol;
}

Symbol BackEnd::defined_function(const char *name, size_t length, bool internal)
{
    HackLock hack;
    cc::AstStorageClass storage{};
    uint32_t flags = 0;
    linkage_flags_of(internal, storage, flags);
    cc::AstQualifiedType type = untold_function_type(unit);
    uint32_t s = cc::ast_builder_symbol(&unit, cc::AstSymbolKind::Function,
                                        name, length, type, storage, flags, 0);
    cc::ast_builder_symbol_define(&unit, s);
    cc::ast_builder_toplevel(&unit, s);
    return Symbol(s);
}

Symbol BackEnd::inline_function(const char *name, size_t length, bool internal)
{
    HackLock hack;
    if (internal)
        return defined_function(name, length, true);
    cc::AstQualifiedType type = untold_function_type(unit);
    uint32_t s = cc::ast_builder_symbol(
        &unit, cc::AstSymbolKind::Function, name, length, type,
        cc::AstStorageClass::None,
        cc::AstSymbolFlagGlobal | cc::AstSymbolFlagDefined |
            cc::AstSymbolFlagLinkonce | cc::AstSymbolFlagWeak |
            cc::AstSymbolFlagComdat,
        0);
    cc::ast_builder_symbol_define(&unit, s);
    cc::ast_builder_toplevel(&unit, s);
    return Symbol(s);
}

Symbol BackEnd::explicitly_instantiated_function(const char *name,
                                                 size_t length)
{
    HackLock hack;
    cc::AstQualifiedType type = untold_function_type(unit);
    uint32_t s = cc::ast_builder_symbol(
        &unit, cc::AstSymbolKind::Function, name, length, type,
        cc::AstStorageClass::None,
        cc::AstSymbolFlagGlobal | cc::AstSymbolFlagDefined |
            cc::AstSymbolFlagWeak | cc::AstSymbolFlagComdat,
        0);
    cc::ast_builder_symbol_define(&unit, s);
    cc::ast_builder_toplevel(&unit, s);
    return Symbol(s);
}

Optional<BackEnd::CpuQuery> BackEnd::x86_cpu_query(const char *name, bool is)
{
    HackLock hack;
    cc::AstCpuQuery found{};
    if (!cc::ast_builder_x86_cpu_query(name, is, &found))
        return none_value;
    return CpuQuery{
        .table = found.table, .word = found.word, .value = found.value};
}

Symbol BackEnd::declared_function(const char *name, size_t length)
{
    HackLock hack;
    cc::AstQualifiedType type = untold_function_type(unit);
    uint32_t s = cc::ast_builder_symbol(
        &unit, cc::AstSymbolKind::Function, name, length, type,
        cc::AstStorageClass::Extern,
        cc::AstSymbolFlagGlobal | cc::AstSymbolFlagUsed, 0);
    cc::ast_builder_toplevel(&unit, s);
    return Symbol(s);
}

void BackEnd::signature_note(Symbol function,
                             codegen::gen::Signature &signature)
{
    HackLock hack;
    if (!vir::target_is_wasm(target()))
        return;
    uint32_t count = 0;
    const uint32_t *words =
        signature.words(&count, codegen::gen::pointer_bytes(target()));
    codegen::codegen_prebuilt_functions(&unit, target())
        ->signature_note(function.reference(), words, count);
}

Symbol BackEnd::library_function(std::string_view name)
{
    HackLock hack;
    /* [impl.clang]: macOS has exp10 by its reserved name alone */
    if (target() == vir::Target::A64Darwin) {
        if (name == "exp10")
            name = "__exp10";
        else if (name == "exp10f")
            name = "__exp10f";
    }
    /* [impl.clang]: -fno-builtin leaves floor to the program, and
       __builtin_floor is WebAssembly's instruction still: the code generator
       tells them apart by the name, as C's */
    if (vir::target_is_wasm(target()) &&
        cc::ast_builder_options(&unit)->no_builtin) {
        OwnedBuffer spelled;
        common::buffer_string_append(spelled.get(), "__builtin_");
        common::buffer_append(spelled.get(), name.data(), name.size());
        Symbol made = declared_function(spelled.data(), spelled.size());
        assembler_name(made, name);
        return made;
    }
    return declared_function(name.data(), name.size());
}

void BackEnd::assembler_name(Symbol symbol, std::string_view name)
{
    HackLock hack;
    cc::ast_builder_symbol_assembler_name(&unit, symbol.reference(),
                                          name.data(), name.size());
}

Symbol BackEnd::weak_function(const char *name, size_t length)
{
    HackLock hack;
    Symbol made = declared_function(name, length);
    cc::ast_builder_symbol_flags_add(&unit, made.reference(),
                                     cc::AstSymbolFlagWeak |
                                         cc::AstSymbolFlagAddressTaken);
    return made;
}

uint32_t BackEnd::label(const char *name, size_t length)
{
    HackLock hack;
    return cc::ast_builder_label(&unit, name, length);
}

Symbol BackEnd::label_address(uint32_t label)
{
    HackLock hack;
    cc::ast_builder_label_address_taken(&unit, label);
    return Symbol(codegen::codegen_label_reference(label));
}

static cc::AstBuilderAsmText assembly_text(CheckedSpan<const char> text)
{
    cc::AstBuilderAsmText made;
    made.text = text.data();
    made.length = text.size();
    return made;
}

static cc::AstQualifiedType object_type(cc::Unit &unit,
                                        codegen::gen::Scalar scalar);

uint32_t BackEnd::assembly(const AssemblyText &text,
                           const OwnedArray<AssemblyOperand> &operands,
                           const OwnedArray<CheckedSpan<const char>> &clobbers,
                           const OwnedArray<uint32_t> &labels)
{
    HackLock hack;
    OwnedArray<cc::AstBuilderAsmOperand> operand_texts;
    for (const AssemblyOperand &operand : operands) {
        cc::AstBuilderAsmOperand made;
        if (!operand.name.empty())
            made.name = assembly_text(operand.name);
        made.constraint = assembly_text(operand.constraint);
        made.type = object_type(unit, operand.scalar);
        if (operand.vector)
            made.type = cc::ast_builder_type_vector(
                &unit, cc::ast_builder_type_basic(cc::AstTypeKind::LongLong),
                2);
        operand_texts.append(made);
    }
    OwnedArray<cc::AstBuilderAsmText> clobber_texts;
    for (CheckedSpan<const char> clobber : clobbers)
        clobber_texts.append(assembly_text(clobber));
    uint32_t node = cc::ast_builder_asm(
        &unit, assembly_text(text.text), text.volatile_, text.inline_,
        text.extended, operand_texts.data(), text.outputs, operand_texts.size(),
        clobber_texts.data(), clobber_texts.size(), labels.data(),
        labels.size());
    return cc::ast_builder_ast(&unit)->nodes[node].a;
}

void BackEnd::file_assembly(CheckedSpan<const char> text)
{
    HackLock hack;
    cc::ast_builder_file_asm(&unit, assembly_text(text));
}

bool BackEnd::warns_of_frames() const
{
    return cc::ast_builder_warns_of_frames(&unit);
}

void BackEnd::frame_site(Symbol function, uint32_t location,
                         std::string_view name)
{
    HackLock hack;
    cc::ast_builder_frame_site(&unit, function.reference(), location, name);
}

/* HACK: each worker's log of the bodies it built: append-only, written by its
   worker alone and published by `count`, so a reader needs no lock */
struct HackBody {
    uint32_t symbol, job, cost;
    bool dropped;
    vir::Function made;
    codegen::gen::NamedBlocks named;
};
struct HackLog {
    static constexpr uint32_t chunk = 1024, chunks = 1024;
    HackBody *at[chunks] = {};
    std::atomic<uint32_t> count = 0;
    HackBody &operator[](uint32_t i) const { return at[i / chunk][i % chunk]; }
};
static constinit HackLog hack_logs[hack_most];
constinit thread_local uint32_t hack_job;
static void hack_body_keep(uint32_t symbol, const vir::Function &body, const codegen::gen::NamedBlocks &named)
{
    HackLog &log = hack_logs[hack_me];
    const uint32_t i = log.count.load(std::memory_order_relaxed);
    if (i / HackLog::chunk >= HackLog::chunks)
        common::out_of_memory();
    if (!log.at[i / HackLog::chunk])
        log.at[i / HackLog::chunk] = static_cast<HackBody *>(CountedHeap::allocate_zeroed(HackLog::chunk * sizeof(HackBody)));
    HackBody &b = log[i];
    b.symbol = symbol;
    b.job = hack_job;
    b.cost = vir::inline_cost(&body);
    b.named = std::move(const_cast<codegen::gen::NamedBlocks &>(named));
    vir::function_copy(&b.made, &body);
    log.count.store(i + 1, std::memory_order_release);
}
void hack_bodies_drop(uint32_t job)
{
    HackLog &log = hack_logs[hack_me];
    for (uint32_t i = log.count.load(std::memory_order_relaxed); i && log[i - 1].job == job; i--)
        log[i - 1].dropped = true;
}
static OwnedArray<uint32_t> hack_of_symbol, hack_of_string, hack_placed;
void BackEnd::hack_begin()
{
    const cc::HackUnit u = cc::ast_builder_hack(&unit);
    hack_first_toplevel = u.toplevel_count;
    hack_first_symbol = u.symbols;
}
/* the order in which a walk from what the unit made before the threads meets
   the symbols and strings */
std::string_view BackEnd::hack_name(Symbol s)
{
    const auto name = cc::ast_builder_symbol_name(&unit, s.reference());
    return {name.data(), name.size()};
}
void BackEnd::hack_order()
{
    const cc::HackUnit u = cc::ast_builder_hack(&unit);
    const codegen::gen::PrebuiltFunctions *functions = codegen::codegen_prebuilt_functions(&unit, target());
    /* (they live until the code is generated) */
    OwnedArray<uint32_t> &of_symbol = hack_of_symbol, &of_string = hack_of_string;
    of_symbol.resize_zeroed(u.symbols);
    of_string.resize_zeroed(u.strings);
    OwnedArray<uint32_t> order;
    uint32_t strings = 0;
    const auto meet = [&](uint32_t reference) {
        const uint32_t kind = reference >> 28, i = reference & 0x0fffffffU;
        if (kind == 0 && i && i < u.symbols && !of_symbol[i]) {
            order.append(i);
            of_symbol[i] = order.size();
        } else if (kind == 1 && i < u.strings && !of_string[i]) {
            of_string[i] = ++strings;
        }
    };
    const auto walk = [&](uint32_t from) {
        for (uint32_t at = from; at < order.size(); at++) {
            const uint32_t s = order[at];
            if (const vir::Function *f = functions->find(s))
                for (uint32_t i = 0; i < f->insn_count; i++)
                    if (f->insns[i].op == vir::Op::Symaddr || f->insns[i].op == vir::Op::Ehtypeid)
                        meet(f->insns[i].a);
            cc::RawData data{};
            if (cc::ast_builder_hack_variable(&unit, s) && cc::ast_builder_data(&unit, s, &data))
                for (uint32_t i = 0; i < data.relocation_count; i++)
                    meet(data.relocations[i].reference);
        }
    };
    for (uint32_t s = 1; s < hack_first_symbol; s++)
        meet(s);
    walk(0);
    /* what no body names, by name */
    OwnedArray<uint32_t> rest;
    OwnedArray<uint8_t> listed;
    listed.resize_zeroed(u.symbols);
    for (uint32_t i = 0; i < u.toplevel_count; i++)
        listed[u.toplevel[i]] = 1;
    for (uint32_t s = hack_first_symbol; s < u.symbols; s++)
        if (!of_symbol[s] && listed[s])
            rest.append(s);
    const auto by_name = [&](uint32_t a, uint32_t b) {
        const auto x = cc::ast_builder_symbol_name(&unit, a), y = cc::ast_builder_symbol_name(&unit, b);
        return x == y ? a < b : x < y;
    };
    /* what is written whether or not something names it, then what no body named */
    OwnedArray<uint32_t> roots, others;
    for (uint32_t s : rest)
        if (codegen::hack_symbol_is_root(&unit, s))
            roots.append(s);
    std::sort(roots.data(), roots.data() + roots.size(), [&](uint32_t a, uint32_t b) {
        const bool x = codegen::hack_symbol_runs_at_start(&unit, a), y = codegen::hack_symbol_runs_at_start(&unit, b);
        return x != y ? y : x ? a < b : by_name(a, b);
    });
    const auto from_each = [&](const OwnedArray<uint32_t> &list) {
        for (uint32_t s : list) {
            const uint32_t from = order.size();
            meet(s);
            walk(from);
        }
    };
    /* (what runs at the start or the end runs in the order it is written: that
       of the numbers, which one thread gave) */
    from_each(roots);
    for (uint32_t s : rest)
        if (!of_symbol[s])
            others.append(s);
    std::sort(others.data(), others.data() + others.size(), by_name);
    from_each(others);
    /* (named by nothing and listed nowhere: never written) */
    for (uint32_t s = hack_first_symbol; s < u.symbols; s++)
        meet(s);
    if (getenv("HACK_ROUNDS"))
        fprintf(stderr, "order: %u symbols, %u roots, %u others sorted by name\n", u.symbols, roots.size(), others.size());
    for (uint32_t i = 0; i < u.strings; i++)
        if (!of_string[i])
            of_string[i] = ++strings;
    std::sort(u.toplevel + hack_first_toplevel, u.toplevel + u.toplevel_count, [&](uint32_t a, uint32_t b) { return of_symbol[a] < of_symbol[b]; });
    if (getenv("HACK_ORDER"))
        for (uint32_t s : order) {
            const auto name = cc::ast_builder_symbol_name(&unit, s);
            uint64_t mix = 0;
            if (const vir::Function *f = functions->find(s)) {
                const auto add = [&](uint64_t v) { mix = (mix ^ v) * 0x9e3779b97f4a7c15U; mix ^= mix >> 29; };
                for (uint32_t i = 0; i < f->insn_count; i++) {
                    vir::Insn in = f->insns[i];
                    if (in.op == vir::Op::Symaddr || in.op == vir::Op::Ehtypeid)
                        in.a = in.a >> 28 == 0 ? of_symbol[in.a] : in.a >> 28 == 1 ? of_string[in.a & 0x0fffffffU] : in.a;
                    uint32_t w[sizeof(vir::Insn) / 4];
                    memcpy(w, &in, sizeof in);
                    for (uint32_t x : w) add(x);
                }
                add(f->slot_count); add(f->block_count); add(f->flags);
                for (uint32_t i = 0; i < f->slot_count; i++) { add(f->slot[i].size); }
            }
            fprintf(stderr, "ORDER %u %u %u %llx %.*s\n", of_symbol[s], s < hack_first_symbol, functions->find(s) ? functions->find(s)->insn_count : 0, static_cast<unsigned long long>(mix), static_cast<int>(name.size()), name.data());
        }
    hack_placed.append(0);
    for (uint32_t s : order)
        hack_placed.append(s);
    hack_symbols_placed = hack_placed.data();
    hack_symbol_ranks = of_symbol.data();
    hack_symbols_ranked = of_symbol.size();
    hack_string_ranks = of_string.data();
    hack_strings_ranked = of_string.size();
}
void BackEnd::hack_merge()
{
    codegen::gen::PrebuiltFunctions *functions = codegen::codegen_prebuilt_functions(&unit, target());
    functions->reduce_note();
    struct Place { uint32_t job, log, at; };
    static uint32_t merged[hack_most];
    OwnedArray<Place> all;
    for (uint32_t l = 0; l < hack_most; l++) {
        const uint32_t end = hack_logs[l].count.load(std::memory_order_acquire);
        for (uint32_t i = merged[l]; i < end; i++)
            if (!hack_logs[l][i].dropped)
                all.append({.job = hack_logs[l][i].job, .log = l, .at = i});
        merged[l] = end;
    }
    std::sort(all.data(), all.data() + all.size(), [](const Place &a, const Place &b) {
        return a.job != b.job ? a.job < b.job : a.at < b.at;
    });
    for (const Place &p : all) {
        const HackBody &b = hack_logs[p.log][p.at];
        functions->hack_add(b.symbol, b.made, b.named, b.cost);
    }
}

void BackEnd::function_body(Symbol function, const vir::Function &body,
                            const codegen::gen::NamedBlocks &named)
{
    if (hack_me) {
        hack_body_keep(function.reference(), body, named);
        return;
    }
    codegen::gen::PrebuiltFunctions *functions =
        codegen::codegen_prebuilt_functions(&unit, target());
    functions->reduce_note();
    functions->add(function.reference(), &body, named);
}

/* the C AST's type of an object held in `scalar`: an integer type of its
   size and signedness, or a pointer (to void: only its size and
   alignment are read) */
static cc::AstQualifiedType object_type(cc::Unit &unit,
                                        codegen::gen::Scalar scalar)
{
    using codegen::gen::Scalar;
    cc::AstTypeKind basic = cc::AstTypeKind::Int;
    switch (scalar) {
    case Scalar::Ptr:
        return cc::ast_builder_type_pointer(
            &unit, cc::ast_builder_type_basic(cc::AstTypeKind::Void));
    case Scalar::Bool:
        basic = cc::AstTypeKind::Bool;
        break;
    case Scalar::I8:
        basic = cc::AstTypeKind::SignedChar;
        break;
    case Scalar::U8:
        basic = cc::AstTypeKind::UnsignedChar;
        break;
    case Scalar::I16:
        basic = cc::AstTypeKind::Short;
        break;
    case Scalar::U16:
        basic = cc::AstTypeKind::UnsignedShort;
        break;
    case Scalar::I32:
        basic = cc::AstTypeKind::Int;
        break;
    case Scalar::U32:
        basic = cc::AstTypeKind::UnsignedInt;
        break;
    /* (a local's slot: static storage has none) */
    case Scalar::Externref:
    case Scalar::I64:
        basic = cc::AstTypeKind::LongLong;
        break;
    case Scalar::U64:
        basic = cc::AstTypeKind::UnsignedLongLong;
        break;
    case Scalar::F32:
        basic = cc::AstTypeKind::Float;
        break;
    case Scalar::F64:
        basic = cc::AstTypeKind::Double;
        break;
    }
    return cc::ast_builder_type_basic(basic);
}

bool BackEnd::has_x86_feature(Symbol function, const char *name)
{
    HackLock hack;
    return cc::ast_builder_symbol_has_x86_feature(&unit, function.reference(),
                                                  name);
}

bool BackEnd::has_wasm_atomics() const
{
    return cc::ast_builder_has_wasm_feature(&unit, ::wasm::FeatureAtomics);
}

Optional<const char *>
BackEnd::wasm_feature_missing(const frontend::WasmBuiltin &row) const
{
    if (row.form == frontend::WasmBuiltinForm::Half)
        return "half-precision lanes (-mfp16)";
    if (!row.feature || cc::ast_builder_has_wasm_feature(&unit, row.feature))
        return none_value;
    switch (row.feature) {
    case ::wasm::FeatureSimd128:
        return "a builtin that needs -msimd128";
    case ::wasm::FeatureRelaxedSimd:
        return "a builtin that needs -mrelaxed-simd";
    case ::wasm::FeatureAtomics:
        return "a builtin that needs -matomics";
    default:
        return "a builtin that needs a target feature not enabled";
    }
}

/* (a half's lane is told by its size alone) */
static cc::AstQualifiedType instruction_type(cc::Unit &unit,
                                             BackEnd::InstructionType type)
{
    if (!type.lane)
        return cc::ast_builder_type_basic(cc::AstTypeKind::Void);
    cc::AstQualifiedType lane = object_type(unit, *type.lane);
    if (type.half)
        lane = cc::ast_builder_type_basic(cc::AstTypeKind::Float16);
    if (!type.lanes)
        return lane;
    return cc::ast_builder_type_vector(&unit, lane, type.lanes);
}

static Optional<BackEnd::Stencil> recorded(cc::Unit &unit, uint32_t record,
                                           Symbol function)
{
    BackEnd::Stencil made{.record = record};
    if (!record ||
        !::codegen::x64_stencil_operands(&unit, record, &made.in_block))
        return none_value;
    made.op = ::codegen::x64_operator_of(&unit, record, function.reference());
    return made;
}

static OwnedArray<cc::AstBuilderOperand>
builtin_operands(cc::Unit &unit,
                 const OwnedArray<BackEnd::InstructionOperand> &operands)
{
    OwnedArray<cc::AstBuilderOperand> made;
    for (const BackEnd::InstructionOperand &operand : operands)
        made.append({.type = instruction_type(unit, operand.type),
                     .constant = operand.constant.has_value(),
                     .value = operand.constant.value_or(0)});
    return made;
}

Optional<BackEnd::Stencil>
BackEnd::stencil(const char *name, InstructionType result,
                 const OwnedArray<InstructionOperand> &operands,
                 Symbol function)
{
    HackLock hack;
    OwnedArray<cc::AstBuilderOperand> made = builtin_operands(unit, operands);
    return recorded(
        unit,
        cc::ast_builder_x86_operands_call(&unit, name, strlen(name),
                                          instruction_type(unit, result),
                                          made.data(), made.size()),
        function);
}

Optional<BackEnd::Stencil>
BackEnd::generic_stencil(const char *name,
                         const OwnedArray<InstructionOperand> &operands,
                         Symbol function)
{
    HackLock hack;
    OwnedArray<cc::AstBuilderOperand> made = builtin_operands(unit, operands);
    return recorded(unit,
                    cc::ast_builder_x86_generic_operands(
                        &unit, name, made.data(), made.size()),
                    function);
}

void BackEnd::variant_pcs(Symbol symbol)
{
    cc::ast_builder_symbol_attribute_flags_add(&unit, symbol.reference(),
                                               CcAttributeFlagVariantPcs);
}

void BackEnd::keep(Symbol object)
{
    HackLock hack;
    cc::ast_builder_symbol_keep(&unit, object.reference());
}

void BackEnd::keep_with(Symbol object, Symbol function)
{
    HackLock hack;
    cc::ast_builder_symbol_with_function(&unit, object.reference(),
                                         function.reference());
}

void BackEnd::selectany(Symbol symbol)
{
    HackLock hack;
    cc::ast_builder_symbol_flags_add(&unit, symbol.reference(),
                                     cc::AstSymbolFlagWeak |
                                         cc::AstSymbolFlagComdat);
}

void BackEnd::imported(Symbol symbol)
{
    HackLock hack;
    cc::ast_builder_symbol_imported(&unit, symbol.reference());
}

void BackEnd::weak(Symbol symbol)
{
    HackLock hack;
    cc::ast_builder_symbol_weak(&unit, symbol.reference());
}

void BackEnd::visibility(Symbol symbol, const char *name)
{
    HackLock hack;
    cc::ast_builder_symbol_visibility(&unit, symbol.reference(), name,
                                      strlen(name));
}

void BackEnd::section(Symbol symbol, const char *name, size_t length)
{
    HackLock hack;
    cc::ast_builder_symbol_section(&unit, symbol.reference(), name, length);
}

void BackEnd::wasm_names(Symbol function, std::string_view import_module,
                         std::string_view import_name,
                         std::string_view export_name)
{
    HackLock hack;
    cc::ast_builder_symbol_wasm_names(&unit, function.reference(),
                                      import_module, import_name, export_name);
}

void BackEnd::alias(Symbol symbol, const char *name, size_t length,
                    bool is_ifunc)
{
    HackLock hack;
    cc::ast_builder_symbol_alias(&unit, symbol.reference(), name, length,
                                 is_ifunc);
}

void BackEnd::target_features(Symbol function, const char *features,
                              size_t length)
{
    HackLock hack;
    cc::ast_builder_symbol_target(&unit, function.reference(), features,
                                  length);
}

void BackEnd::always_inline(Symbol function)
{
    HackLock hack;
    cc::ast_builder_symbol_flags_add(&unit, function.reference(),
                                     cc::AstSymbolFlagAlwaysInline);
    codegen::codegen_prebuilt_functions(&unit, target())->always_inline_note();
}

void BackEnd::inline_written(Symbol function)
{
    HackLock hack;
    codegen::codegen_prebuilt_functions(&unit, target())
        ->inline_written_note(function.reference());
}

void BackEnd::preserve(Symbol function, CallingConvention convention)
{
    HackLock hack;
    /* (what AAPCS64's vector variant keeps besides, a caller here saves; no
       such function is defined: Lowering refuses one) */
    if (convention == CallingConvention::Standard ||
        convention == CallingConvention::Arm64Vector)
        return;
    AstPreserve kept = AstPreserve::Most;
    if (convention == CallingConvention::PreserveAll)
        kept = AstPreserve::All;
    cc::ast_builder_symbol_preserve(&unit, function.reference(), kept);
}

void BackEnd::in_group(Symbol member, const char *name, size_t length)
{
    HackLock hack;
    cc::ast_builder_symbol_comdat(&unit, member.reference(), name, length);
}

bool BackEnd::elf() const
{
    int target = cc::ast_builder_options(&unit)->target;
    return target != pp::PpDarwin && !pp::target_is_windows(target);
}

void BackEnd::named(Symbol object)
{
    HackLock hack;
    if (is_unoptimized())
        keep(object);
}

SymbolVisibility BackEnd::default_visibility() const
{
    switch (cc::ast_builder_options(&unit)->default_visibility) {
    case obj::StvHidden:
        return SymbolVisibility::Hidden;
    case obj::StvProtected:
        return SymbolVisibility::Protected;
    default:
        return SymbolVisibility::Default;
    }
}

bool BackEnd::hides_inlines() const
{
    return cc::ast_builder_options(&unit)->inlines_hidden != 0;
}

bool BackEnd::merges_constants() const
{
    return cc::ast_builder_options(&unit)->merge_constants != 0;
}

bool BackEnd::guards_any_array() const
{
    return cc::ast_builder_options(&unit)->target == pp::PpDarwin;
}

bool BackEnd::protects_stack() const
{
    return cc::ast_builder_options(&unit)->sprot != 0;
}

bool BackEnd::is_unoptimized() const
{
    return !cc::ast_builder_options(&unit)->opt;
}

bool BackEnd::strict_aliasing() const
{
    return cc::ast_builder_options(&unit)->optimize.strict_aliasing;
}

bool BackEnd::finite_loops() const
{
    return cc::ast_builder_options(&unit)->finite_loops != 0;
}

void BackEnd::requests(Symbol symbol, const SymbolAttributes &asked)
{
    HackLock hack;
    struct Row {
        SymbolRequest request;
        uint32_t flag;
    };
    static constexpr auto rows = std::to_array<Row>({
        {.request = SymbolRequest::Optnone, .flag = CcAttributeFlagOptnone},
        {.request = SymbolRequest::ReturnsTwice,
         .flag = CcAttributeFlagTailReturnsTwice},
        {.request = SymbolRequest::NotTailCalled,
         .flag = CcAttributeFlagTailNotCalled},
        {.request = SymbolRequest::DisableTailCalls,
         .flag = CcAttributeFlagTailDisable},
        {.request = SymbolRequest::Retain, .flag = CcAttributeFlagRetain},
    });
    uint32_t flags = 0;
    for (const Row &row : rows)
        if (asked.asks(row.request))
            flags |= row.flag;
    if (asked.naked)
        flags |= CcAttributeFlagNaked;
    if (asked.used)
        flags |= CcAttributeFlagUsed;
    if (flags)
        cc::ast_builder_symbol_attribute_flags_add(&unit, symbol.reference(),
                                                   flags);
    if (asked.pure || asked.const_)
        cc::ast_builder_symbol_purity(&unit, symbol.reference(), asked.const_);
    /* ([impl.clang]: optnone and naked are not inlined either) */
    if (asked.asks(SymbolRequest::Noinline) || asked.naked ||
        asked.asks(SymbolRequest::Optnone))
        cc::ast_builder_symbol_flags_add(&unit, symbol.reference(),
                                         cc::AstSymbolFlagNoinline);
}

bool BackEnd::asm_address_is_direct(const codegen::gen::FunctionBuilder &b,
                                    codegen::gen::Value address, bool names_r12)
{
    HackLock hack;
    return b.asm_address_is_direct(&unit, address, names_r12);
}

void BackEnd::thread_model(Symbol object, ThreadModel model)
{
    HackLock hack;
    /* (numbered as the back end's TlsModel) */
    static_assert(static_cast<int>(ThreadModel::GlobalDynamic) ==
                      static_cast<int>(cc::TlsModel::GlobalDynamic) &&
                  static_cast<int>(ThreadModel::LocalExec) ==
                      static_cast<int>(cc::TlsModel::LocalExec));
    cc::ast_builder_symbol_tls_model(&unit, object.reference(),
                                     static_cast<cc::TlsModel>(model));
}

void BackEnd::run_at(Symbol function, bool first, bool last, uint32_t priority)
{
    HackLock hack;
    if (first)
        cc::ast_builder_symbol_constructor(&unit, function.reference());
    if (last)
        cc::ast_builder_symbol_destructor(&unit, function.reference());
    if (priority)
        cc::ast_builder_symbol_priority(&unit, function.reference(), priority);
}

void BackEnd::run_in_order(const OwnedArray<Symbol> &functions)
{
    HackLock hack;
    uint32_t place = 0;
    for (Symbol function : functions)
        cc::ast_builder_symbol_start_order(&unit, function.reference(),
                                           ++place);
}

OwnedArray<Symbol> BackEnd::names_in(Symbol function)
{
    HackLock hack;
    OwnedArray<Symbol> names;
    const vir::Function *body =
        codegen::codegen_prebuilt_functions(&unit, target())
            ->find(function.reference());
    if (!body)
        return names;
    for (uint32_t i = 0; i < body->insn_count; i++)
        if (body->insns[i].op == vir::Op::Symaddr)
            names.append(Symbol(body->insns[i].a));
    return names;
}

Symbol BackEnd::declared_object(const char *name, size_t length,
                                codegen::gen::Scalar scalar)
{
    HackLock hack;
    uint32_t s = cc::ast_builder_symbol(
        &unit, cc::AstSymbolKind::Variable, name, length,
        object_type(unit, scalar), cc::AstStorageClass::Extern,
        cc::AstSymbolFlagGlobal | cc::AstSymbolFlagUsed, 0);
    cc::ast_builder_toplevel(&unit, s);
    return Symbol(s);
}

Symbol BackEnd::defined_object(const char *name, size_t length,
                               codegen::gen::Scalar scalar, int64_t value,
                               bool read_only, ObjectLinkage linkage)
{
    HackLock hack;
    cc::AstQualifiedType type = object_type(unit, scalar);
    if (read_only)
        type =
            cc::ast_builder_type_qualified(&unit, type, cc::AstQualifierConst);
    cc::AstStorageClass storage{};
    uint32_t flags = 0;
    object_linkage(linkage, storage, flags);
    uint32_t s = cc::ast_builder_symbol(&unit, cc::AstSymbolKind::Variable,
                                        name, length, type, storage, flags, 0);
    /* a float's bytes are its own 32 bits (the model keeps the double of
       the same value) */
    if (scalar == codegen::gen::Scalar::F32)
        value = common::float_of_kept(static_cast<uint64_t>(value));
    /* (zero: no bytes, the object goes to .bss) */
    if (value) {
        /* the targets are little-endian: the value's low bytes, as many
           as the scalar has */
        std::array<uint8_t, 8> bytes{};
        vbytes_store_u64(bytes.data(), std::bit_cast<uint64_t>(value));
        uint32_t size = codegen::gen::scalar_size(scalar);
        /* (wasm32: a pointer in memory has four bytes) */
        if (scalar == codegen::gen::Scalar::Ptr &&
            target() == vir::Target::Wasm32)
            size = 4;
        cc::ast_builder_symbol_raw_data(&unit, s, bytes.data(), size);
    }
    cc::ast_builder_toplevel(&unit, s);
    return Symbol(s);
}

/* an object of class type as the C symbol table holds it: an array of
   unsigned char of its size, aligned as the class */
static cc::AstQualifiedType bytes_type(cc::Unit &unit, uint64_t size)
{
    return cc::ast_builder_type_array(
        &unit, cc::ast_builder_type_basic(cc::AstTypeKind::UnsignedChar), size,
        true);
}

Symbol BackEnd::object(const char *name, size_t length, uint64_t size,
                       uint32_t alignment, bool constant, ObjectLinkage linkage)
{
    HackLock hack;
    cc::AstStorageClass storage{};
    uint32_t flags = 0;
    object_linkage(linkage, storage, flags);
    cc::AstQualifiedType type = bytes_type(unit, size);
    if (constant)
        type =
            cc::ast_builder_type_qualified(&unit, type, cc::AstQualifierConst);
    uint32_t s = cc::ast_builder_symbol(&unit, cc::AstSymbolKind::Variable,
                                        name, length, type, storage, flags, 0);
    cc::ast_builder_symbol_align(&unit, s, alignment);
    cc::ast_builder_toplevel(&unit, s);
    return Symbol(s);
}

codegen::gen::Value
BackEnd::thread_address(Symbol object, bool defined,
                        codegen::gen::FunctionBuilder &b) const
{
    const cc::TlsModel model = cc::tls_model_choose(
        *cc::ast_builder_options(&unit),
        cc::ast_builder_symbol_tls_model(&unit, object.reference()), defined);
    return b.thread_address(object.reference(), cc::tls_address_way(model));
}

void BackEnd::align(Symbol object, uint32_t alignment)
{
    HackLock hack;
    cc::ast_builder_symbol_align(&unit, object.reference(), alignment);
}

/* the bytes of `symbol`, with the addresses as the unit's relocations */
void BackEnd::raw_data(uint32_t symbol, CheckedSpan<const uint8_t> bytes,
                       CheckedSpan<const StoredAddress> addresses,
                       Optional<Symbol> before)
{
    HackLock hack;
    relocations.resize(0);
    for (const StoredAddress &stored : addresses) {
        uint8_t size = 8;
        if (stored.in_image || target() == vir::Target::Wasm32)
            size = 4;
        relocations.append({.offset = stored.offset,
                            .reference = stored.symbol.reference(),
                            .addend = stored.addend,
                            .size = size,
                            .image_relative = stored.in_image});
    }
    uint32_t reference = 0;
    if (before)
        reference = before->reference();
    cc::ast_builder_symbol_raw_data(&unit, symbol, bytes.data(), bytes.size(),
                                    relocations.data(), relocations.size(),
                                    reference);
}

void BackEnd::contents(Symbol object, CheckedSpan<const uint8_t> bytes,
                       CheckedSpan<const StoredAddress> addresses)
{
    HackLock hack;
    /* (zeros need no bytes: .bss) */
    bool zero = addresses.empty();
    for (uint32_t i = 0; zero && i < bytes.size(); i++)
        zero = bytes[i] == 0;
    if (!zero)
        raw_data(object.reference(), bytes, addresses);
}

void BackEnd::contents(Symbol object, const ObjectData &data)
{
    HackLock hack;
    contents(object, {data.bytes.data(), data.bytes.size()},
             {data.addresses.data(), data.addresses.size()});
}

Symbol BackEnd::defined_data(const OwnedBuffer &name, const ObjectData &data,
                             uint32_t alignment, ObjectLinkage linkage,
                             bool kept)
{
    HackLock hack;
    return defined_contents(name.data(), name.size(), data, alignment, true,
                            linkage, kept);
}

Symbol BackEnd::defined_contents(const char *name, size_t length,
                                 const ObjectData &data, uint32_t alignment,
                                 bool constant, ObjectLinkage linkage,
                                 bool kept)
{
    HackLock hack;
    cc::AstStorageClass storage{};
    uint32_t flags = 0;
    object_linkage(linkage, storage, flags);
    if (kept)
        flags &= ~static_cast<uint32_t>(cc::AstSymbolFlagLinkonce);
    cc::AstQualifiedType type = bytes_type(unit, data.bytes.size());
    if (constant)
        type =
            cc::ast_builder_type_qualified(&unit, type, cc::AstQualifierConst);
    uint32_t s = cc::ast_builder_symbol(&unit, cc::AstSymbolKind::Variable,
                                        name, length, type, storage, flags, 0);
    cc::ast_builder_symbol_align(&unit, s, alignment);
    raw_data(s, {data.bytes.data(), data.bytes.size()},
             {data.addresses.data(), data.addresses.size()}, data.before);
    cc::ast_builder_toplevel(&unit, s);
    return Symbol(s);
}

Symbol BackEnd::string_literal(const uint8_t *bytes, uint32_t count,
                               uint8_t size)
{
    HackLock hack;
    uint8_t kind = lex::LexTokenString;
    if (size == 2)
        kind = lex::LexTokenUtf16String;
    if (size == 4)
        kind = lex::LexTokenUtf32String;
    return Symbol(cc::ast_reference_string(
        cc::ast_builder_string_data(&unit, bytes, count, size, kind)));
}

Symbol BackEnd::declared_bytes(const char *name, size_t length, uint64_t size,
                               uint32_t alignment, bool thread)
{
    HackLock hack;
    uint32_t flags = cc::AstSymbolFlagGlobal | cc::AstSymbolFlagUsed;
    if (thread)
        flags |= cc::AstSymbolFlagThread;
    uint32_t s = cc::ast_builder_symbol(&unit, cc::AstSymbolKind::Variable,
                                        name, length, bytes_type(unit, size),
                                        cc::AstStorageClass::Extern, flags, 0);
    cc::ast_builder_symbol_align(&unit, s, alignment);
    cc::ast_builder_toplevel(&unit, s);
    return Symbol(s);
}

Symbol BackEnd::start_function(const char *name, size_t length, bool internal)
{
    HackLock hack;
    Symbol made = defined_function(name, length, internal);
    cc::ast_builder_symbol_constructor(&unit, made.reference());
    return made;
}

} // namespace cplusplus::sema

} // extern "C++"
