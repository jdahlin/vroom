/*
 * The binary form of a unit (SPEC-vir.md 11a): what an object compiled for link-time optimization holds.
 *
 * A header, then the unit's tables and functions one after another, each array as it lies in memory: reading is
 * copying.  It is no exchange format: the header names the opcodes and records it was written with, and a compiler
 * that has others refuses it.  The hash over the rest finds a file that is cut off or damaged, and every length is
 * checked against the bytes there are before anything is allocated.  What the functions say is not checked here:
 * vir::verify does that.
 */
#include "common/attributes.h"
#include "common/hash.h"
#include "common/record-stream.h"
#include "vir-internal.h"

namespace vir
{

namespace
{

/* raised when a record or the order of the tables changes */
constexpr uint32_t FORMAT = 1;
constexpr uint32_t MAGIC = 0x42524956; /* "VIRB" */

/* an item's type that has bytes (vir::Item) */
constexpr uint8_t ITEM_BYTES = 0xfe;

struct Header {
    uint32_t magic, format;
    uint64_t opcodes; /* opcodes_fingerprint */
    uint64_t size;    /* the bytes behind the header */
    uint64_t hash;    /* ... and their hash */
};
static_assert(sizeof(Header) == 32);

/* the numbers of the opcodes and what they are called */
uint64_t opcodes_fingerprint()
{
    uint64_t hash = common::fnv1a_seed;
    for (uint32_t i = 0; i < vir::op_count; i++) {
        const char *name = vir::opcode_table[i].name;
        if (name)
            hash = common::hash_fnv1a(name, strlen(name), hash);
        hash = common::hash_fnv1a_byte(hash, 0);
    }
    return hash;
}

void string_write(common::Buffer *b, const char *s, size_t n)
{
    common::buffer_value_append(b, static_cast<uint64_t>(n));
    common::buffer_append(b, s, n);
}

void strings_write(common::Buffer *b, const char *const *strings, uint32_t n)
{
    common::buffer_value_append(b, n);
    for (uint32_t i = 0; i < n; i++)
        string_write(b, strings[i], strlen(strings[i]));
}

void function_write(common::Buffer *b, vir::Function f, uint32_t symbol)
{
    common::RecordWriter stream{.out = b};
    common::buffer_value_append(b, symbol);
    common::buffer_value_append(b, f.version);
    common::buffer_value_append(b, f.target);
    common::buffer_value_append(b, f.symbol);
    common::buffer_value_append(b, f.signature);
    common::buffer_value_append(b, f.flags);
    common::buffer_value_append(b, f.personality);
    common::buffer_value_append(b, f.constant_count);
    common::buffer_value_append(b,
                                static_cast<uint32_t>(f.debug_values_dropped));
    stream.array(f.insns, f.insn_count);
    stream.array(f.blocks, f.block_count);
    stream.array(f.slot, f.slot_count);
    stream.array(f.extra, f.extra_count);
    stream.array(f.locations, f.location_count);
    stream.array(f.debug_values, f.debug_value_count);
}

template <class T> T value(common::RecordReader &r)
{
    T v{};
    r(v);
    return v;
}

const char *string_read(common::RecordReader &r, vir::Unit *u)
{
    const auto n = value<uint64_t>(r);
    const char *at = r.take(n);
    if (!at)
        return "";
    return vir::unit_string_copy(u, at, n);
}

template <class T> T *array_read(common::RecordReader &r, uint32_t *n)
{
    *n = r.count(sizeof(T));
    const size_t size = size_t{*n} * sizeof(T);
    auto *array = static_cast<T *>(malloc(size + 1));
    if (!array)
        common::out_of_memory();
    if (const char *at = r.take(size))
        memcpy(static_cast<void *>(array), at, size);
    return array;
}

const char **strings_read(common::RecordReader &r, vir::Unit *u, uint32_t *n)
{
    *n = r.count(sizeof(uint64_t));
    auto **strings = static_cast<const char **>(
        u->memory.allocate((size_t{*n} + 1) * sizeof(const char *)));
    for (uint32_t i = 0; i < *n; i++)
        strings[i] = string_read(r, u);
    return strings;
}

void function_read(common::RecordReader &r, vir::Unit *u)
{
    u->function_symbols.push_back(value<uint32_t>(r));
    vir::Function &f = u->functions.emplace_back();
    f.version = value<uint32_t>(r);
    f.target = value<vir::Target>(r);
    f.symbol = value<uint32_t>(r);
    f.signature = value<uint32_t>(r);
    f.flags = value<uint32_t>(r);
    f.personality = value<uint32_t>(r);
    f.constant_count = value<uint32_t>(r);
    f.debug_values_dropped = value<uint32_t>(r) != 0;
    f.insns = array_read<vir::Insn>(r, &f.insn_count);
    f.blocks = array_read<vir::Block>(r, &f.block_count);
    f.slot = array_read<vir::Slot>(r, &f.slot_count);
    f.extra = array_read<uint32_t>(r, &f.extra_count);
    f.locations = array_read<vir::Location>(r, &f.location_count);
    f.debug_values = array_read<vir::DebugValue>(r, &f.debug_value_count);
}

} // namespace

void unit_write(common::Buffer *b, const vir::Unit *u)
{
    const size_t start = b->n;
    common::buffer_value_append(b, Header{});
    common::buffer_value_append(b, u->version);
    common::buffer_value_append(b, u->target);
    common::buffer_value_append(b, u->symbols.size());
    for (const vir::UnitSymbol &s : u->symbols) {
        string_write(b, s.name, strlen(s.name));
        common::buffer_value_append(b, static_cast<uint32_t>(s.kind));
        common::buffer_value_append(b, s.align);
        common::buffer_value_append(b, s.item_count);
        common::buffer_value_append(b, s.item_first);
        common::buffer_value_append(b, s.line);
        common::buffer_value_append(b, s.column);
    }
    common::RecordWriter{.out = b}.elements(u->signatures);
    common::RecordWriter{.out = b}.elements(u->signature_words);
    common::buffer_value_append(b, u->asms.size());
    for (const vir::UnitAsm &a : u->asms) {
        string_write(b, a.asm_template, strlen(a.asm_template));
        common::buffer_value_append(b, a.labels);
        strings_write(b, a.outputs, a.output_count);
        strings_write(b, a.inputs, a.input_count);
        strings_write(b, a.clobbers, a.clobber_count);
    }
    common::buffer_value_append(b, u->item.size());
    for (const vir::Item &item : u->item) {
        common::buffer_value_append(b, uint32_t{item.type});
        common::buffer_value_append(b, item.symbol);
        common::buffer_value_append(b, item.value);
        if (item.type == ITEM_BYTES)
            common::buffer_append(b, item.bytes, item.value);
    }
    common::buffer_value_append(b, u->functions.size());
    for (uint32_t i = 0; i < u->functions.size(); i++)
        function_write(b, u->functions[i], u->function_symbols[i]);
    if (b->failed)
        return;
    const char *body = b->p + start + sizeof(Header);
    const size_t size = b->n - start - sizeof(Header);
    const Header header = {.magic = MAGIC,
                           .format = FORMAT,
                           .opcodes = opcodes_fingerprint(),
                           .size = size,
                           .hash = common::hash_fnv1a(body, size)};
    memcpy(b->p + start, &header, sizeof header);
}

const char *unit_read(vir::Unit *u, const char *bytes, size_t n)
{
    common::RecordReader r{.at = bytes, .left = n};
    const auto header = value<Header>(r);
    if (!r.ok || header.magic != MAGIC)
        return "not VIR";
    if (header.format != FORMAT || header.opcodes != opcodes_fingerprint())
        return "VIR of another version of the compiler";
    if (header.size != r.left ||
        header.hash != common::hash_fnv1a(r.at, r.left))
        return "damaged VIR";
    u->version = value<uint32_t>(r);
    u->target = value<vir::Target>(r);
    for (uint32_t k = r.count(sizeof(uint64_t)); k > 0 && r.ok; k--) {
        vir::UnitSymbol &s = u->symbols.emplace_back();
        s.name = string_read(r, u);
        s.kind = static_cast<vir::SymbolKind>(value<uint32_t>(r));
        s.align = value<uint32_t>(r);
        s.item_count = value<uint32_t>(r);
        s.item_first = value<uint32_t>(r);
        s.line = value<uint32_t>(r);
        s.column = value<uint32_t>(r);
    }
    r.elements(u->signatures);
    r.elements(u->signature_words);
    for (uint32_t k = r.count(sizeof(uint64_t)); k > 0 && r.ok; k--) {
        vir::UnitAsm &a = u->asms.emplace_back();
        a.asm_template = string_read(r, u);
        a.labels = value<uint32_t>(r);
        a.outputs = strings_read(r, u, &a.output_count);
        a.inputs = strings_read(r, u, &a.input_count);
        a.clobbers = strings_read(r, u, &a.clobber_count);
    }
    for (uint32_t k = r.count(sizeof(uint64_t)); k > 0 && r.ok; k--) {
        vir::Item &item = u->item.emplace_back();
        item.type = static_cast<uint8_t>(value<uint32_t>(r));
        item.symbol = value<uint32_t>(r);
        item.value = value<uint64_t>(r);
        if (item.type != ITEM_BYTES)
            continue;
        if (const char *at = r.take(item.value))
            item.bytes = vir::unit_string_copy(u, at, item.value);
    }
    for (uint32_t k = r.count(sizeof(uint64_t)); k > 0 && r.ok; k--)
        function_read(r, u);
    if (!r.ok || r.left)
        return "damaged VIR";
    return nullptr;
}

} // namespace vir
