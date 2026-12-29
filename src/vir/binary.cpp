/*
 * The binary form of a unit (SPEC-vir.md 11a): what an object compiled for link-time optimization holds.
 *
 * A header, then the unit's tables and functions one after another, each array as it lies in memory: reading is
 * copying.  It is no exchange format: the header names the opcodes and records it was written with, and a compiler
 * that has others refuses it.  The hash over the rest finds a file that is cut off or damaged, and every length is
 * checked against the bytes there are before anything is allocated.  What the functions say is not checked here:
 * vir::verify does that.
 */
#include <bit>
#include <type_traits>

#include "common/attributes.h"
#include "common/hash.h"
#include "vir-internal.h"

namespace vir
{

namespace
{

static_assert(std::endian::native == std::endian::little,
              "the records are written as they lie in memory");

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

template <class T> void array_write(common::Buffer *b, const T *p, uint32_t n)
{
    static_assert(std::has_unique_object_representations_v<T>);
    common::buffer_value_append(b, n);
    common::buffer_append(b, p, size_t{n} * sizeof(T));
}

void strings_write(common::Buffer *b, const char *const *strings, uint32_t n)
{
    common::buffer_value_append(b, n);
    for (uint32_t i = 0; i < n; i++)
        string_write(b, strings[i], strlen(strings[i]));
}

void function_write(common::Buffer *b, const vir::Function &f, uint32_t symbol)
{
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
    array_write(b, f.insns, f.insn_count);
    array_write(b, f.blocks, f.block_count);
    array_write(b, f.slot, f.slot_count);
    array_write(b, f.extra, f.extra_count);
    array_write(b, f.locations, f.location_count);
    array_write(b, f.debug_values, f.debug_value_count);
}

/* the bytes not read yet; once something does not fit, `ok` is false and everything read is 0 */
struct Reader {
    const char *p;
    size_t left;
    bool ok = true;

    const char *take(size_t n)
    {
        if (!ok || n > left) {
            ok = false;
            return nullptr;
        }
        const char *at = p;
        p += n;
        left -= n;
        return at;
    }
    template <class T> T value()
    {
        T v{};
        if (const char *at = take(sizeof(T)))
            memcpy(&v, at, sizeof(T));
        return v;
    }
    /* a count of things that take at least `size` bytes each */
    uint32_t count(size_t size)
    {
        const auto n = value<uint32_t>();
        if (n > left / size)
            ok = false;
        if (!ok)
            return 0;
        return n;
    }
};

const char *string_read(Reader &r, vir::Unit *u)
{
    const auto n = r.value<uint64_t>();
    const char *at = r.take(n);
    if (!at)
        return "";
    return vir::unit_string_copy(u, at, n);
}

template <class T> T *array_read(Reader &r, uint32_t *n)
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

template <class T> void vector_read(Reader &r, common::vector<T> &out)
{
    const uint32_t n = r.count(sizeof(T));
    if (n)
        memcpy(static_cast<void *>(out.extend(n)),
               r.take(size_t{n} * sizeof(T)), size_t{n} * sizeof(T));
}

const char **strings_read(Reader &r, vir::Unit *u, uint32_t *n)
{
    *n = r.count(sizeof(uint64_t));
    auto **strings = static_cast<const char **>(
        u->memory.allocate((size_t{*n} + 1) * sizeof(const char *)));
    for (uint32_t i = 0; i < *n; i++)
        strings[i] = string_read(r, u);
    return strings;
}

void function_read(Reader &r, vir::Unit *u)
{
    u->function_symbols.push_back(r.value<uint32_t>());
    vir::Function &f = u->functions.emplace_back();
    f.version = r.value<uint32_t>();
    f.target = r.value<vir::Target>();
    f.symbol = r.value<uint32_t>();
    f.signature = r.value<uint32_t>();
    f.flags = r.value<uint32_t>();
    f.personality = r.value<uint32_t>();
    f.constant_count = r.value<uint32_t>();
    f.debug_values_dropped = r.value<uint32_t>() != 0;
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
    array_write(b, u->signatures.data(), u->signatures.size());
    array_write(b, u->signature_words.data(), u->signature_words.size());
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
    Reader r = {.p = bytes, .left = n};
    const auto header = r.value<Header>();
    if (!r.ok || header.magic != MAGIC)
        return "not VIR";
    if (header.format != FORMAT || header.opcodes != opcodes_fingerprint())
        return "VIR of another version of the compiler";
    if (header.size != r.left || header.hash != common::hash_fnv1a(r.p, r.left))
        return "damaged VIR";
    u->version = r.value<uint32_t>();
    u->target = r.value<vir::Target>();
    for (uint32_t k = r.count(sizeof(uint64_t)); k > 0 && r.ok; k--) {
        vir::UnitSymbol &s = u->symbols.emplace_back();
        s.name = string_read(r, u);
        s.kind = static_cast<vir::SymbolKind>(r.value<uint32_t>());
        s.align = r.value<uint32_t>();
        s.item_count = r.value<uint32_t>();
        s.item_first = r.value<uint32_t>();
        s.line = r.value<uint32_t>();
        s.column = r.value<uint32_t>();
    }
    vector_read(r, u->signatures);
    vector_read(r, u->signature_words);
    for (uint32_t k = r.count(sizeof(uint64_t)); k > 0 && r.ok; k--) {
        vir::UnitAsm &a = u->asms.emplace_back();
        a.asm_template = string_read(r, u);
        a.labels = r.value<uint32_t>();
        a.outputs = strings_read(r, u, &a.output_count);
        a.inputs = strings_read(r, u, &a.input_count);
        a.clobbers = strings_read(r, u, &a.clobber_count);
    }
    for (uint32_t k = r.count(sizeof(uint64_t)); k > 0 && r.ok; k--) {
        vir::Item &item = u->item.emplace_back();
        item.type = static_cast<uint8_t>(r.value<uint32_t>());
        item.symbol = r.value<uint32_t>();
        item.value = r.value<uint64_t>();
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
