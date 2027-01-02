/*
 * The VIR interpreter (include/vir/interpret.h; SPEC-vir.md section 13, doc/PLAN-vir-passes.md
 * P1).  One function at a time, values as 128-bit patterns, memory as sparse 4 KiB pages:
 *
 *   slot s       at SLOT_BASE + s * 2^32 (s the caller's number: RunOptions::slot_numbers): an access outside [0, size) of its slot is UB
 *   alloca k     at ALLOCA_BASE + k * 2^32 (the frame's, like a slot, without bounds)
 *   symbol x     at SYMBOL_BASE + hash(name) * 2^28
 *   argument g   at ARGUMENT_BASE + g * 2^28 (a pointer piece or a memory group)
 *   anything else is outside memory too
 *
 * Bytes nobody wrote read as a hash of the seed and the address, so two runs with one seed see
 * the same memory.  The log is text: one line per call, volatile access and return, then the
 * bytes changed outside the frame.
 */
#include "common/hash.h"
#include "common/bytes.h"
#include "common/int128.h"
#include <algorithm>
#include "common/keep-extremum.h"
#include "float-constants.h"
#include <array>
#include <bit>
#include <limits>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string_view>

#include "common/attributes.h"
#include "common/fail.h"
#include "common/hash-table.h"
#include "common/vector.h"

namespace
{
/* an allocation of the interpreter, or the job's out-of-memory failure (common/fail.h) */
template <typename T> T *interpret_checked(void *p)
{
    if (!p)
        common::out_of_memory();
    return static_cast<T *>(p);
}
} // namespace
#include "vir/interpret.h"
#include "vir/pass.h"

namespace vir
{
namespace
{

constexpr uint64_t SLOT_BASE = 0x7ff0000000000000ull;
constexpr uint64_t ALLOCA_BASE = 0x7fe0000000000000ull;
constexpr uint64_t SYMBOL_BASE = 0x1000000000000000ull;
constexpr uint32_t symbol_bits = 28;
constexpr uint64_t most_symbol_bytes = 1ull << symbol_bits;
constexpr uint64_t ARGUMENT_BASE = 0x2000000000000000ull;
constexpr uint64_t RESULT_BASE = 0x3000000000000000ull;
/* const_allocate's block k, at k * 2^32 */
constexpr uint64_t HEAP_BASE = 0x5000000000000000ull;
constexpr uint64_t LABEL_BASE = 0x4000000000000000ull;
constexpr uint64_t PAGE = 4096;

uint64_t mix(uint64_t x)
{
    return common::splitmix64(&x);
}

uint64_t name_hash(std::string_view s)
{
    return mix(common::hash_bytes(s.data(), s.size()));
}

/* a value: a scalar in lo (an i32 or f32 in its low half), a vector in lo (lanes 0..) and hi, the
   upper half of one of 32 bytes in top */
struct Value {
    uint64_t lo = 0, hi = 0;
    std::array<uint64_t, 2> top = {};
};

/* what is modelled of vectors of 32 bytes: they are moved, joined and taken apart */
bool moves_wide_vector(vir::Op op)
{
    return op == vir::Op::Load || op == vir::Op::Vjoin || op == vir::Op::Bparam;
}

/* what a program's run keeps of a symbol; its number is where it is */
struct Object {
    uint32_t symbol;
    bool is_loaded; /* the host was asked for its data */
    uint64_t size;
};

struct Page {
    uint64_t base;
    std::array<uint8_t, PAGE> bytes;
    std::array<uint64_t, PAGE / 64> written;
};

uint32_t lane_bits(vir::Type t)
{
    switch (t) {
    case vir::Type::F32x4:
    case vir::Type::I32x4:
        return 32;
    case vir::Type::F64x2:
    case vir::Type::I64x2:
        return 64;
    case vir::Type::I16x8:
        return 16;
    default:
        return 0;
    }
}

uint64_t lane_get(Value v, vir::Type t, uint32_t i)
{
    uint32_t w = lane_bits(t), bit = i * w;
    uint64_t word = v.lo;

    if (bit >= 64) {
        word = v.hi;
        bit -= 64;
    }
    if (w == 64)
        return word;
    return (word >> bit) & ((1ull << w) - 1);
}

void lane_set(Value *v, vir::Type t, uint32_t i, uint64_t x)
{
    uint32_t w = lane_bits(t), bit = i * w;
    uint64_t *word = &v->lo;

    if (bit >= 64) {
        word = &v->hi;
        bit -= 64;
    }
    if (w == 64) {
        *word = x;
        return;
    }
    uint64_t mask = ((1ull << w) - 1) << bit;
    *word = (*word & ~mask) | ((x << bit) & mask);
}

uint32_t lane_count(vir::Type t)
{
    uint32_t w = lane_bits(t);

    if (!w)
        return 0;
    return 128 / w;
}

int64_t sign_extend(uint64_t x, uint32_t bits)
{
    if (bits >= 64)
        return static_cast<int64_t>(x);
    uint64_t m = 1ull << (bits - 1);
    x &= (1ull << bits) - 1;
    return static_cast<int64_t>((x ^ m) - m);
}

/* a scalar integer type's width in bits (ptr: 64) */
uint32_t int_bits(vir::Type t)
{
    if (t == vir::Type::I32 || t == vir::Type::F32)
        return 32;
    return 64;
}

uint64_t truncate(uint64_t x, vir::Type t)
{
    if (int_bits(t) == 32)
        return x & 0xffffffffull;
    return x;
}

float as_f32(uint64_t x)
{
    return std::bit_cast<float>(static_cast<uint32_t>(x));
}
double as_f64(uint64_t x)
{
    return std::bit_cast<double>(x);
}
uint64_t from_f32(float f)
{
    return std::bit_cast<uint32_t>(f);
}
uint64_t from_f64(double d)
{
    return std::bit_cast<uint64_t>(d);
}

/* IEEE half bits to double (exact) */
double half_to_double(uint32_t h)
{
    uint32_t sign = (h >> 15) & 1, e = (h >> 10) & 31, m = h & 1023;
    double r = 0.0;

    if (e == 31) {
        if (m)
            r = std::numeric_limits<double>::quiet_NaN();
        else
            r = INFINITY;
    } else if (e == 0) {
        r = ldexp(static_cast<double>(m), -24);
    } else {
        r = ldexp(static_cast<double>(m | 1024), static_cast<int>(e) - 25);
    }
    if (sign)
        r = -r;
    return r;
}

uint32_t crc32c_byte(uint32_t crc, uint8_t b)
{
    crc ^= b;
    for (int k = 0; k < 8; k++) {
        if (crc & 1)
            crc = (crc >> 1) ^ 0x82f63b78u;
        else
            crc >>= 1;
    }
    return crc;
}

class Machine
{
  public:
    Machine(const vir::Function *f, const vir::Unit *u,
            const vir::RunOptions &o, common::Buffer *log)
        : f_(f), u_(u), options_(o), log_(log)
    {
    }
    ~Machine();
    vir::RunReport run();
    vir::RunReport run_program(const RunHost &host, uint8_t *result,
                               uint64_t result_size);
    vir::RunPlace place(uint64_t address);
    bool copy_out(uint64_t address, uint64_t size, uint8_t *bytes);
    bool finish_program();

  private:
    /* ---- a program's run ---- */
    const RunHost *host_ = nullptr;
    common::vector<Object> objects_;
    common::vector<const uint32_t *> data_; /* data_address's words */
    uint8_t *result_ = nullptr;
    uint64_t result_size_ = 0;
    uint64_t stack_ = SLOT_BASE; /* the end of the frames' slots */
    uint64_t *slot_addresses_ = nullptr;
    const Value *arguments_ = nullptr; /* the pieces of the call being run */
    struct Block {
        uint64_t size;
        uint32_t align;
        bool is_gone;
        bool is_global; /* read only, and may be the result's */
    };
    common::vector<Block> heap_;
    uint64_t unnamed_ = 0; /* its variadic ones, eight bytes for each */
    uint32_t depth_ = 0;

    uint32_t object_of(uint32_t symbol);
    void load_object(uint32_t k);
    bool has_large_object();
    bool check_program(uint64_t addr, uint64_t n);
    bool call_program(const vir::Insn *in, uint32_t id);
    /* the block an address is in, none: null */
    Block *block_at(uint64_t address);
    bool call_heap(std::string_view name, const Value *a, uint32_t n,
                   uint32_t id);
    bool pass_unnamed(const vir::Function &caller, const vir::Insn *in);
    bool start_list(uint64_t list);
    bool call_function(const vir::Function *called, const vir::Insn *in,
                       const Value *arguments, uint32_t id);
    bool call_library(std::string_view name, const Value *a, uint32_t n,
                      uint32_t id);
    uint32_t return_pieces(const vir::Insn *in);
    bool call_itself(const vir::Insn *in, uint32_t id);
    void enter_activation();
    bool move_bytes(uint64_t to, uint64_t from, uint64_t n);
    void enter_frame();
    void run_blocks();

    const vir::Function *f_;
    const vir::Unit *u_;
    const vir::RunOptions &options_;
    common::Buffer *log_;
    vir::RunReport report_ = {};
    bool stopped_ = false;
    Value *values_ = nullptr;
    common::vector<Value> pool_; /* the pieces of multi results */
    /* the slot of each number (slot_number's inverse); slot_count: none */
    uint32_t *slot_of_number_ = nullptr;
    uint32_t slot_number_count_ = 0;
    /* the most activations of f_ at one time: each has slot_number_count_ numbers for its slots */
    uint32_t activations_ = 1;
    common::unordered_map<uint64_t, Page *> pages_; /* by their first address */
    uint32_t block_ = 0, at_ = 0; /* the instruction being run, for reports */
    uint64_t calls_ = 0;
    /* where pointers were stored: a load of those bytes as anything else reads an address as
       an integer, as p2i does (more than the array holds: every such load counts) */
    std::array<uint64_t, 64> pointer_stores_ = {};
    uint32_t pointer_store_count_ = 0;
    bool pointer_stores_full_ = false;
    std::array<uint64_t, 256>
        alloca_sizes_{}; /* the size of each alloca's area */
    uint32_t allocas_ =
        0; /* the live ones: stackrestore releases the later ones */
    uint32_t allocas_high_ =
        0; /* the most ever live: their areas are the frame's */

    void fail(vir::RunStatus s, const char *fmt, ...) VFORMAT(3, 4);
    Page *page(uint64_t base, bool create);
    bool check(uint64_t addr, uint64_t n);
    uint32_t based_on(uint32_t v) const;
    bool check_based(uint32_t v, uint64_t addr);
    uint64_t unwritten_word(uint64_t seed, uint64_t addr) const;
    bool byte_changed(const Page &p, uint64_t o) const;
    uint8_t byte_read(uint64_t addr);
    void byte_write(uint64_t addr, uint8_t b);
    bool in_literal(uint64_t addr) const;
    bool read(uint64_t addr, uint64_t n, uint8_t *out);
    bool write(uint64_t addr, uint64_t n, const uint8_t *in);
    uint64_t pool_add(uint32_t n);
    const char *symbol_name(uint32_t s);
    bool library_power(std::string_view name, const vir::Insn &call,
                       const uint32_t *args, Value *result) const;
    std::string_view called_name(uint32_t s);
    uint32_t slot_number(uint32_t s) const
    {
        if (options_.slot_numbers)
            return options_.slot_numbers[s];
        return s;
    }
    /* the slot at an address from SLOT_BASE on; slot_count: none */
    uint32_t slot_at(uint64_t addr) const
    {
        uint64_t number = (addr - SLOT_BASE) >> 32;
        if (number >= uint64_t{slot_number_count_} * activations_)
            return f_->slot_count;
        return slot_of_number_[number % slot_number_count_];
    }
    uint64_t symbol_address(uint32_t s, uint64_t addend);
    uint64_t data_address(const uint32_t *words);
    const uint32_t *data_at(uint64_t addr) const;
    static constexpr uint64_t data_address_first()
    {
        return SYMBOL_BASE + (uint64_t{1} << 54);
    }
    Value constant(const vir::Insn *in);
    Value argument(const vir::Insn *in);
    void value_log(vir::Type t, Value v)
    {
        value_log(log_, t, v);
    }
    static void value_log(common::Buffer *out, vir::Type t, Value v);
    bool step(const vir::Insn *in, uint32_t id, uint32_t *next_block);
    bool integer(const vir::Insn *in, Value a, Value b, Value *r);
    bool floating(const vir::Insn *in, Value a, Value b, Value c, Value *r);
    bool vector(const vir::Insn *in, Value a, Value b, Value c, Value *r);
    bool call(const vir::Insn *in, uint32_t id);
    bool copy_bytes(uint64_t to, uint64_t from, uint64_t n);
    bool bulk_allowed(const char *name, uint64_t n);
    bool jump(uint32_t to, const uint32_t *args);
    void memory_log();
    /* addr lies in a slot or an alloca area this run may have used: the frame, not logged */
    bool in_frame(uint64_t addr) const
    {
        uint64_t areas = static_cast<uint64_t>(allocas_high_ + 1) << 32;

        if (host_)
            return true; /* (nothing is an input) */
        return (addr >= SLOT_BASE && slot_at(addr) < f_->slot_count) ||
               (addr >= ALLOCA_BASE + (1ull << 32) &&
                addr - ALLOCA_BASE < areas);
    }
    void rmw_log(const vir::Insn *in, uint64_t addr, uint32_t w, uint64_t old,
                 uint64_t now, bool wrote);
};

Machine::~Machine()
{
    for (const auto &page : pages_)
        free(page.second);
    pages_.release();
    free(values_);
    pool_.release();
    free(slot_of_number_);
    objects_.release();
}

void Machine::fail(vir::RunStatus s, const char *fmt, ...)
{
    va_list ap;
    int n = 0;

    report_.status = s;
    stopped_ = true;
    n = snprintf(report_.message.data(), report_.message.size(),
                 "@%s b%u.%u: ", vir::function_name(u_, f_), block_,
                 at_ - f_->blocks[block_].first);
    if (n < 0 || static_cast<size_t>(n) >= report_.message.size())
        return;
    va_start(ap, fmt);
    vsnprintf(report_.message.data() + n,
              report_.message.size() - static_cast<size_t>(n), fmt, ap);
    va_end(ap);
}

Page *Machine::page(uint64_t base, bool create)
{
    auto known = pages_.find(base);
    if (known != pages_.end())
        return known->second;
    if (!create)
        return nullptr;
    Page *p = interpret_checked<Page>(malloc(sizeof(Page)));
    p->base = base;
    p->written = {};
    /* (a frame page's unwritten bytes are never read from it: byte_read) */
    for (uint64_t k = 0; k < PAGE && !in_frame(base); k += 8) {
        uint64_t h = unwritten_word(options_.seed, base + k);
        memcpy(p->bytes.data() + k, &h, 8);
    }
    pages_.try_emplace(base, p);
    return p;
}

/* the object value v is based on as 6.3 follows it through ptradd: 1 + s for slot s,
   BASED_SYMBOL | x for symbol x, 0 for anything else (the exposed set, or a select or block
   parameter, whose alternatives are not followed) */
constexpr uint32_t BASED_SYMBOL = 1u << 31;
uint32_t Machine::based_on(uint32_t v) const
{
    for (uint32_t depth = 0; depth < 64 && v < f_->insn_count; depth++) {
        const vir::Insn *in = &f_->insns[v];

        if (in->op == vir::Op::Slotaddr)
            return 1 + in->a;
        if (in->op == vir::Op::Symaddr)
            return BASED_SYMBOL | in->a;
        if (in->op != vir::Op::Ptradd)
            return 0;
        v = in->a;
    }
    return 0;
}

/* an access at addr through the pointer v stays in the slot v is based on (6.2): a pointer
   moved from one slot onto the next is UB to access, whatever the bounds of that next one */
bool Machine::check_based(uint32_t v, uint64_t addr)
{
    if (!options_.check_based)
        return true;
    uint32_t o = based_on(v);

    if (!o || (o & BASED_SYMBOL))
        return true;
    uint32_t s = o - 1;
    if (addr >= SLOT_BASE && slot_at(addr) == s)
        return true;
    /* (a slot of 4 GiB or more does not fit its 2^32 stride: not a run to compare) */
    if (f_->slot[s].size > (1ull << 32)) {
        fail(vir::RunStatus::Unsupported, "slot $%u of %llu bytes", s,
             static_cast<unsigned long long>(f_->slot[s].size));
        return false;
    }
    if (addr < SLOT_BASE && SLOT_BASE - addr <= (1ull << 31))
        return true; /* (check says: before $0) */
    fail(vir::RunStatus::Ub, "access through a pointer based on $%u outside it",
         s);
    return false;
}

/* an access of n bytes at addr is allowed (else a report) */
bool Machine::check(uint64_t addr, uint64_t n)
{
    if (!n)
        return true;
    if (host_)
        return check_program(addr, n);
    if ((f_->flags & vir::VirFunctionFlagNullinvalid) && addr == 0) {
        fail(vir::RunStatus::Ub, "access at null");
        return false;
    }
    if (f_->slot_count && addr < SLOT_BASE &&
        SLOT_BASE - addr <= (1ull << 31)) {
        fail(vir::RunStatus::Ub, "access of %llu bytes before $0",
             static_cast<unsigned long long>(n));
        return false;
    }
    if (addr >= SLOT_BASE && slot_at(addr) < f_->slot_count) {
        uint32_t s = slot_at(addr);
        uint64_t off = addr & 0xffffffffull;

        if (off + n > f_->slot[s].size) {
            fail(vir::RunStatus::Ub,
                 "access of %llu bytes at $%u%+lld, outside its %llu bytes",
                 static_cast<unsigned long long>(n), s,
                 static_cast<long long>(off),
                 static_cast<unsigned long long>(f_->slot[s].size));
            return false;
        }
        return true;
    }
    uint64_t areas = static_cast<uint64_t>(allocas_high_ + 1) << 32;
    if (addr >= ALLOCA_BASE && addr - ALLOCA_BASE < areas) {
        auto k = static_cast<uint32_t>((addr - ALLOCA_BASE) >> 32);
        uint64_t off = addr & 0xffffffffull;

        if (k > allocas_) {
            fail(vir::RunStatus::Ub, "access of alloca %u after stackrestore",
                 k);
            return false;
        }
        if (k == 0 || off + n > alloca_sizes_[k - 1]) {
            fail(vir::RunStatus::Ub,
                 "access of %llu bytes at alloca %u%+lld, outside its area",
                 static_cast<unsigned long long>(n), k,
                 static_cast<long long>(off));
            return false;
        }
        return true;
    }
    /* an integer address in the alloca region the run never allocated: an alloca there
       later would take over its bytes, so not a run to compare */
    if (addr >= ALLOCA_BASE && addr < SLOT_BASE - (1ull << 31)) {
        fail(vir::RunStatus::Unsupported,
             "access at 0x%llx, in the interpreter's alloca region",
             static_cast<unsigned long long>(addr));
        return false;
    }
    if (addr >= SLOT_BASE && addr < SLOT_BASE + (1ull << 48))
        report_.past_slots = true;
    report_.outside = true;
    return true;
}

/* the small number of the word at addr (RunOptions::small_word) */
static uint64_t small_number(uint64_t seed, uint64_t addr)
{
    uint64_t h = mix(seed ^ mix(addr));
    if (h & 256)
        return h & 7;
    return h & 0xf8; /* (as an address: aligned) */
}

/* the 8 bytes at addr, a multiple of 8, before anything is written there */
uint64_t Machine::unwritten_word(uint64_t seed, uint64_t addr) const
{
    if (!options_.small_word || in_frame(addr))
        return mix(seed ^ mix(addr));
    uint64_t word = small_number(seed, addr);
    if (options_.small_word == 4)
        word |= small_number(seed, addr + 4) << 32;
    return word;
}

uint8_t Machine::byte_read(uint64_t addr)
{
    if (const uint32_t *words = data_at(addr)) {
        const uint64_t at = addr & 0xfffffff;
        if (at >= uint64_t{words[0]} * 4)
            return 0;
        return vir::data_byte(words, at);
    }
    Page *p = page(addr & ~(PAGE - 1), false);
    uint64_t o = addr & (PAGE - 1);
    bool written = p && (p->written[o / 64] >> (o % 64) & 1);
    if (in_frame(addr) && !written)
        report_.unwritten = true;
    /* (an alloca area used again keeps its old bytes but not their written bits: an
       unwritten frame byte is the seed's, as on its first use) */
    if (p && (written || !in_frame(addr)))
        return p->bytes[o];
    if (options_.unwritten_zero && in_frame(addr))
        return 0;
    uint64_t seed = options_.seed;
    /* (outside memory is an input: it stays the same) */
    if (options_.unwritten_seed && in_frame(addr))
        seed = options_.unwritten_seed;
    return static_cast<uint8_t>(unwritten_word(seed, addr & ~7ull) >>
                                (8 * (addr & 7)));
}

void Machine::byte_write(uint64_t addr, uint8_t b)
{
    Page *p = page(addr & ~(PAGE - 1), true);
    uint64_t o = addr & (PAGE - 1);

    p->bytes[o] = b;
    p->written[o / 64] |= 1ull << (o % 64);
}

/* addr is in a string literal or another constant object */
bool Machine::in_literal(uint64_t addr) const
{
    if (!u_ || addr < SYMBOL_BASE)
        return false;
    uint64_t number = (addr - SYMBOL_BASE) >> 28;
    for (uint32_t s = 0; s < u_->symbols.size(); s++) {
        uint32_t k = s;
        if (options_.symbol_numbers)
            k = options_.symbol_numbers[s];
        if (k == number)
            return !strncmp(u_->symbols[s].name, ".L.str", 6) ||
                   (options_.constant_symbols && options_.constant_symbols[s]);
    }
    return false;
}

/* the words that addr is in, those of a `data`; nullptr: it is in none.  They are in no page: what the program
   wrote is compared, and these it did not write */
const uint32_t *Machine::data_at(uint64_t addr) const
{
    if (addr < data_address_first() || addr >= ARGUMENT_BASE)
        return nullptr;
    const uint64_t k = (addr - data_address_first()) >> 28;
    return k < data_.size() ? data_[static_cast<uint32_t>(k)] : nullptr;
}

bool Machine::read(uint64_t addr, uint64_t n, uint8_t *out)
{
    if (const uint32_t *words = data_at(addr)) {
        const uint64_t from = addr & 0xfffffff;
        if (from + n > uint64_t{words[0]} * 4) {
            fail(vir::RunStatus::Ub, "a read outside the words of a data");
            return false;
        }
        for (uint64_t i = 0; i < n; i++)
            out[i] = vir::data_byte(words, from + i);
        return true;
    }
    if (!check(addr, n))
        return false;
    if (!report_.literal && in_literal(addr))
        report_.literal = true;
    if (addr >= SYMBOL_BASE && addr < ARGUMENT_BASE)
        report_.symbols = true;
    for (uint64_t i = 0; i < n; i++)
        out[i] = byte_read(addr + i);
    return true;
}

/* what const-calls makes of a call: a power of an int, as the run-time library computes it, or
   pow's of the exponent 0 or 1, or of 1 */
bool Machine::library_power(std::string_view name, const vir::Insn &call,
                            const uint32_t *args, Value *result) const
{
    const bool is_single = call.type == vir::Type::F32;
    const uint64_t base = values_[args[0]].lo, second = values_[args[1]].lo;
    double x = 0, product = 1;

    if ((!is_single && call.type != vir::Type::F64) ||
        f_->insns[args[0]].type != call.type)
        return false;
    if (is_single)
        x = as_f32(base);
    else
        x = as_f64(base);
    if (name == "pow" || name == "powf") {
        double exponent = 0;
        if (is_single)
            exponent = as_f32(second);
        else
            exponent = as_f64(second);
        if (x != 1 && exponent != 0 && exponent != 1)
            return false;
        if (x != 1 && exponent == 1) {
            result->lo = base;
            return true;
        }
    } else if (name == "__powidf2" || name == "__powisf2") {
        const auto n = static_cast<int32_t>(second);
        auto left = static_cast<uint32_t>(n);
        bool first = true;

        if (n < 0)
            left = 0 - left;
        /* (each product rounded to its type) */
        for (; left; left >>= 1) {
            if (left & 1 && first)
                product = x;
            else if (left & 1)
                product *= x;
            first = first && !(left & 1);
            x *= x;
            if (is_single) {
                product = static_cast<float>(product);
                x = static_cast<float>(x);
            }
        }
        if (n < 0)
            product = 1 / product;
    } else {
        return false;
    }
    if (is_single)
        result->lo = from_f32(static_cast<float>(product));
    else
        result->lo = from_f64(product);
    return true;
}

bool Machine::write(uint64_t addr, uint64_t n, const uint8_t *in)
{
    const Block *block = block_at(addr);
    if ((block && block->is_global) || data_at(addr)) {
        fail(vir::RunStatus::Ub, "a write to what is read-only");
        return false;
    }
    if (!check(addr, n))
        return false;
    for (uint64_t i = 0; i < n; i++)
        byte_write(addr + i, in[i]);
    return true;
}

uint64_t Machine::pool_add(uint32_t n)
{
    uint64_t at = pool_.size();
    pool_.extend(n);
    return at;
}

const char *Machine::symbol_name(uint32_t s)
{
    if (u_ && s < u_->symbols.size())
        return u_->symbols[s].name;
    return "?";
}

/* the name of a function called: without the `.7` that the printer puts behind the name of a
   second symbol of one name, `abort` as declared twice */
std::string_view Machine::called_name(uint32_t s)
{
    std::string_view name = symbol_name(s);
    const size_t digits = name.find_last_not_of("0123456789");

    if (digits != std::string_view::npos && digits != 0 &&
        digits + 1 < name.size() && name[digits] == '.')
        name.remove_suffix(name.size() - digits);
    return name;
}

uint64_t Machine::symbol_address(uint32_t s, uint64_t addend)
{
    /* the symbol's index in the unit, or its number: the same in the runs before and after a
       pass, and distinct for distinct symbols (6.1) */
    if (host_)
        s = object_of(s);
    if (options_.symbol_numbers)
        s = options_.symbol_numbers[s];
    return SYMBOL_BASE + ((static_cast<uint64_t>(s) & 0x3ffffff) << 28) +
           addend;
}

/* the words of a `data`, words[0] of them: the same ones have one address.  Behind the symbols */
uint64_t Machine::data_address(const uint32_t *words)
{
    uint32_t k = 0;

    while (k < data_.size() &&
           !std::equal(words, words + 1 + words[0], data_[k]))
        k++;
    const uint64_t at = data_address_first() + (uint64_t{k} << 28);
    if (k == data_.size())
        data_.push_back(words);
    return at;
}

Value Machine::constant(const vir::Insn *in)
{
    uint64_t v = static_cast<uint64_t>(in->b) | static_cast<uint64_t>(in->c)
                                                    << 32;
    Value r;

    switch (in->op) {
    case vir::Op::Iconst:
    case vir::Op::Fconst:
        r.lo = v;
        break;
    case vir::Op::Symaddr:
        r.lo = symbol_address(in->a, v);
        break;
    case vir::Op::Slotaddr:
        if (host_) {
            r.lo = slot_addresses_[in->a] + v;
            break;
        }
        r.lo = SLOT_BASE + v +
               ((slot_number(in->a) + uint64_t{depth_} * slot_number_count_)
                << 32);
        break;
    case vir::Op::Labeladdr:
        r.lo = LABEL_BASE + in->a;
        break;
    default:
        break;
    }
    return r;
}

/* a generated argument piece of type t, number k */
Value Machine::argument(const vir::Insn *in)
{
    const uint32_t *sig = f_->extra + f_->signature;
    uint32_t ngroups = vir::signature_group_count(sig[0]), index = 0;
    Value r;

    /* its position among the argument pieces, as RunOptions::args counts them */
    for (uint32_t g = 0; g < ngroups && g < in->a; g++) {
        uint32_t w0 = sig[3 + 2 * g];
        uint32_t kind = vir::group_kind(w0);

        if (kind == vir::VirGroupReg)
            index += vir::group_piece_count(w0);
        else if (kind == vir::VirGroupMem)
            index++;
    }
    index += in->b;
    if (host_) {
        bool has_result = vir::group_kind(sig[1]) == vir::VirGroupSret;
        if (in->a == vir::GROUP_RESULT)
            return arguments_[0];
        return arguments_[index + static_cast<uint32_t>(has_result)];
    }
    if (arguments_)
        return arguments_[index];
    if (in->a == vir::GROUP_RESULT) {
        r.lo = RESULT_BASE;
        return r;
    }
    uint32_t w0 = sig[3 + 2 * in->a];
    if (options_.args) {
        /* (a memory group's piece is its address; a vector piece takes the high half from
           args_hi, 0 without it) */
        if (index < options_.arg_count) {
            r.lo = options_.args[index];
            if (options_.args_hi)
                r.hi = options_.args_hi[index];
        }
        if (!vir::type_is_vector(in->type)) {
            r.lo = truncate(r.lo, in->type);
            r.hi = 0;
        }
        return r;
    }
    if (vir::group_kind(w0) == vir::VirGroupMem) {
        r.lo = ARGUMENT_BASE + (static_cast<uint64_t>(in->a) << 28);
        return r;
    }
    uint64_t h = mix(options_.seed * 0x10001 + index);
    if (vir::type_is_vector(in->type)) {
        r.lo = h;
        r.hi = mix(h + 1);
        return r;
    }
    switch (in->type) {
    case vir::Type::Ptr:
        r.lo = ARGUMENT_BASE + (static_cast<uint64_t>(in->a) << 28) +
               (static_cast<uint64_t>(in->b) << 24);
        break;
    case vir::Type::F32:
    case vir::Type::F64: {
        static constexpr std::array<double, 8> some = {
            0.0, 1.0, -1.0, 0.5, 3.25, -1e10, 1e-3, 65536.0};
        double d = 0.0;
        if (h & 1)
            d = some[(h >> 1) & 7];
        else
            d = static_cast<double>(static_cast<int32_t>(h >> 32)) / 256.0;
        if (in->type == vir::Type::F32)
            r.lo = from_f32(static_cast<float>(d));
        else
            r.lo = from_f64(d);
        break;
    }
    default:
        if (options_.small_word) {
            if (h & 1)
                r.lo = 256 + ((h >> 8) & 0xfff);
            else if (h & 2)
                r.lo = (h >> 8) & 15;
            break;
        }
        switch (h & 3) {
        case 0:
            r.lo = (h >> 8) & 15;
            break;
        case 1:
            r.lo = static_cast<uint64_t>(-static_cast<int64_t>((h >> 8) & 15));
            break;
        case 2:
            r.lo = (h >> 8) & 0xffff;
            break;
        default:
            r.lo = h;
            break;
        }
        break;
    }
    return r;
}

/* the log's numbers as bytes appended directly: a printf per value was the interpreter's largest cost */
static void log_hex(common::Buffer *b, unsigned long long v, int min_digits)
{
    std::array<char, 18> t{};
    int n = 0;
    do {
        t[static_cast<size_t>(n++)] = "0123456789abcdef"[v & 15];
        v >>= 4;
    } while (v);
    while (n < min_digits)
        t[static_cast<size_t>(n++)] = '0';
    std::array<char, 18> o{};
    int k = 0;
    o[static_cast<size_t>(k++)] = '0';
    o[static_cast<size_t>(k++)] = 'x';
    while (n)
        o[static_cast<size_t>(k++)] = t[static_cast<size_t>(--n)];
    common::buffer_append(b, o.data(), static_cast<size_t>(k));
}

static void log_decimal(common::Buffer *b, unsigned v)
{
    std::array<char, 12> t{};
    int n = 0;
    do {
        t[static_cast<size_t>(n++)] = static_cast<char>('0' + v % 10);
        v /= 10;
    } while (v);
    std::array<char, 12> o{};
    for (int k = 0; k < n; k++)
        o[static_cast<size_t>(k)] = t[static_cast<size_t>(n - 1 - k)];
    common::buffer_append(b, o.data(), static_cast<size_t>(n));
}

void Machine::value_log(common::Buffer *out, vir::Type t, Value v)
{
    if (vir::type_is_vector(t)) {
        common::buffer_string_append(out, vir::type_name(t));
        common::buffer_string_append(out, ":");
        log_hex(out, v.hi, 16); /* ("0x", then 32 digits in all) */
        std::array<char, 18> lo{};
        int k = 0;
        for (int sh = 60; sh >= 0; sh -= 4)
            lo[static_cast<size_t>(k++)] = "0123456789abcdef"[v.lo >> sh & 15];
        common::buffer_append(out, lo.data(), 16);
    } else {
        common::buffer_string_append(out, vir::type_name_or_unknown(t));
        common::buffer_string_append(out, ":");
        log_hex(out, truncate(v.lo, t), 1);
    }
}

bool Machine::integer(const vir::Insn *in, Value va, Value vb, Value *r)
{
    vir::Type t = in->type;
    uint32_t bits = int_bits(t);
    uint64_t a = truncate(va.lo, t), b = truncate(vb.lo, t);
    int64_t sa = sign_extend(a, bits), sb = sign_extend(b, bits);
    uint64_t x = 0;
    bool nsw = in->flags & vir::VirInsnFlagNsw,
         nuw = in->flags & vir::VirInsnFlagNuw;
    bool exact = in->flags & vir::VirInsnFlagExact;
    bool signed_overflow = false, unsigned_overflow = false;
    int64_t smin = sign_extend(1ull << (bits - 1), bits);

    switch (in->op) {
    case vir::Op::Add:
        x = a + b;
        unsigned_overflow = truncate(x, t) < a;
        signed_overflow =
            sign_extend(x, bits) != static_cast<common::Int128>(sa) + sb;
        break;
    case vir::Op::Sub:
        x = a - b;
        unsigned_overflow = b > a;
        signed_overflow =
            sign_extend(x, bits) != static_cast<common::Int128>(sa) - sb;
        break;
    case vir::Op::Mul: {
        x = a * b;
        common::UInt128 p = static_cast<common::UInt128>(a) * b;
        unsigned_overflow = p != truncate(x, t);
        signed_overflow =
            sign_extend(x, bits) != static_cast<common::Int128>(sa) * sb;
        break;
    }
    case vir::Op::Neg:
        x = 0 - a;
        unsigned_overflow = a != 0;
        signed_overflow = sa == smin;
        break;
    case vir::Op::Sdiv:
    case vir::Op::Srem:
    case vir::Op::Udiv:
    case vir::Op::Urem:
        if (!b) {
            fail(vir::RunStatus::Ub, "division by zero");
            return false;
        }
        if (in->op == vir::Op::Udiv) {
            x = a / b;
            if (exact && a % b) {
                fail(vir::RunStatus::Ub, "exact udiv with a remainder");
                return false;
            }
        } else if (in->op == vir::Op::Urem) {
            x = a % b;
        } else if (sa == smin && sb == -1) {
            if (in->op == vir::Op::Sdiv)
                x = static_cast<uint64_t>(smin);
            else
                x = 0;
        } else if (in->op == vir::Op::Sdiv) {
            x = static_cast<uint64_t>(sa / sb);
            if (exact && sa % sb) {
                fail(vir::RunStatus::Ub, "exact sdiv with a remainder");
                return false;
            }
        } else {
            x = static_cast<uint64_t>(sa % sb);
        }
        break;
    case vir::Op::And:
        x = a & b;
        break;
    case vir::Op::Or:
        x = a | b;
        break;
    case vir::Op::Xor:
        x = a ^ b;
        break;
    case vir::Op::Shl:
    case vir::Op::Lshr:
    case vir::Op::Ashr: {
        uint32_t s = static_cast<uint32_t>(vb.lo) & (bits - 1);
        if (in->op == vir::Op::Shl) {
            x = truncate(a << s, t);
            unsigned_overflow = (x >> s) != a;
            signed_overflow = sign_extend(x, bits) >> s != sa;
        } else {
            if (in->op == vir::Op::Lshr)
                x = a >> s;
            else
                x = static_cast<uint64_t>(sa >> s);
            if (exact && s && (a & ((1ull << s) - 1))) {
                fail(vir::RunStatus::Ub, "exact shift drops a one bit");
                return false;
            }
        }
        break;
    }
    case vir::Op::Umulhi:
        x = static_cast<uint64_t>((static_cast<common::UInt128>(a) * b) >> 64);
        break;
    case vir::Op::Smulhi:
        x = static_cast<uint64_t>((static_cast<common::Int128>(sa) * sb) >> 64);
        break;
    case vir::Op::Not:
        x = ~a;
        break;
    case vir::Op::Clz:
    case vir::Op::Ctz:
        if (!a && (in->flags & vir::VirInsnFlagNz)) {
            fail(vir::RunStatus::Ub, "nz count of zero");
            return false;
        }
        if (!a)
            x = bits;
        else if (in->op == vir::Op::Ctz)
            x = static_cast<uint64_t>(std::countr_zero(a));
        else
            x = static_cast<uint64_t>(std::countl_zero(a)) - (64 - bits);
        break;
    case vir::Op::Rotl: {
        int count = static_cast<int>(b & (bits - 1));

        if (bits == 32)
            x = std::rotl(static_cast<uint32_t>(a), count);
        else
            x = std::rotl(a, count);
        break;
    }
    case vir::Op::Popcnt:
        x = static_cast<uint64_t>(std::popcount(a));
        break;
    case vir::Op::Bswap:
        x = std::byteswap(a);
        if (bits == 32)
            x >>= 32;
        break;
    default:
        return false;
    }
    if (in->op == vir::Op::Add || in->op == vir::Op::Sub ||
        in->op == vir::Op::Mul || in->op == vir::Op::Neg ||
        in->op == vir::Op::Shl) {
        if (nsw && signed_overflow) {
            fail(vir::RunStatus::Ub, "nsw overflow");
            return false;
        }
        if (nuw && unsigned_overflow) {
            fail(vir::RunStatus::Ub, "nuw overflow");
            return false;
        }
    }
    r->lo = truncate(x, t);
    return true;
}

bool integer_compare(uint32_t code, uint64_t a, uint64_t b, uint32_t bits)
{
    int64_t sa = sign_extend(a, bits), sb = sign_extend(b, bits);

    switch (code) {
    case 0:
        return a == b;
    case 1:
        return a != b;
    case 2:
        return sa < sb;
    case 3:
        return sa <= sb;
    case 4:
        return sa > sb;
    case 5:
        return sa >= sb;
    case 6:
        return a < b;
    case 7:
        return a <= b;
    case 8:
        return a > b;
    default:
        return a >= b;
    }
}

float magnitude(float x)
{
    return fabsf(x);
}
double magnitude(double x)
{
    return fabs(x);
}
float square_root(float x)
{
    return sqrtf(x);
}
double square_root(double x)
{
    return sqrt(x);
}
float fused(float a, float b, float c)
{
    return fmaf(a, b, c);
}
double fused(double a, double b, double c)
{
    return fma(a, b, c);
}

/* C's fmin or fmax of a and b: `better` when a is the one, `first` when it is among two zeros */
template <class F> F number_extreme(F a, F b, bool better, bool first)
{
    if (isnan(b) || better)
        return a;
    if (a == b && first)
        return a;
    return b;
}

/* one float operation in the precision of t */
template <class F> F float_op(vir::Op op, F a, F b, F c, uint32_t flags)
{
    switch (op) {
    case vir::Op::Fadd:
        return a + b;
    case vir::Op::Fsub:
        return a - b;
    case vir::Op::Fmul:
        return a * b;
    case vir::Op::Fdiv:
        return a / b;
    case vir::Op::Fmin:
        if (flags & vir::VirInsnFlagNumber)
            return number_extreme(a, b, a < b, signbit(a));
        if (a < b)
            return a;
        return b;
    case vir::Op::Fmax:
        if (flags & vir::VirInsnFlagNumber)
            return number_extreme(a, b, a > b, !signbit(a));
        if (a > b)
            return a;
        return b;
    case vir::Op::Fneg:
        return -a;
    case vir::Op::Fabs:
        return magnitude(a);
    case vir::Op::Fsqrt:
        return square_root(a);
    case vir::Op::Fround:
        return static_cast<F>(vir::number_round(
            static_cast<double>(a), static_cast<vir::RoundingMode>(flags)));
    default: /* fma */
        if (flags & vir::VirInsnFlagNegp)
            a = -a;
        if (flags & vir::VirInsnFlagNegc)
            c = -c;
        return fused(a, b, c);
    }
}

/* the library's function of x and y (sqrt, fabs: of x), as math-calls computes it */
template <class F>
F math_value(vir::MathFunction::Operation operation, F x, F y)
{
    if (operation == vir::MathFunction::Operation::SquareRoot)
        return square_root(x);
    if (operation == vir::MathFunction::Operation::Magnitude)
        return magnitude(x);
    if (x != x ||
        (operation == vir::MathFunction::Operation::Maximum && y > x) ||
        (operation == vir::MathFunction::Operation::Minimum && y < x))
        return y;
    return x;
}
/* x and y are zeros of different signs, or two NaNs that are not the same: which one fmin and fmax give is open
   (C11 F.10.9.2, IEEE 754 6.2.3) */
template <class F> bool is_extreme_open(F x, F y)
{
    return (x == 0 && y == 0) || (isnan(x) && isnan(y));
}
bool is_extreme_open(vir::Type t, uint64_t x, uint64_t y)
{
    if (t == vir::Type::F32)
        return x != y && is_extreme_open(as_f32(x), as_f32(y));
    return x != y && is_extreme_open(as_f64(x), as_f64(y));
}

Value math_result(const vir::MathFunction &m, Value x, Value y)
{
    if (m.type == vir::Type::I64) {
        uint64_t number = x.lo, sign = x.lo >> 63;
        if (m.operation == vir::MathFunction::Operation::MagnitudeOfInt)
            number = static_cast<uint32_t>(x.lo), sign = number >> 31;
        if (sign)
            number = 0 - number;
        if (m.operation == vir::MathFunction::Operation::MagnitudeOfInt)
            number = static_cast<uint32_t>(number);
        return {.lo = number};
    }
    if (m.type == vir::Type::F32)
        return {.lo = from_f32(
                    math_value(m.operation, as_f32(x.lo), as_f32(y.lo)))};
    return {.lo =
                from_f64(math_value(m.operation, as_f64(x.lo), as_f64(y.lo)))};
}

/* the bits of a number of type t, those of one certain NaN for each */
uint64_t nan_as_one(vir::Type t, uint64_t bits)
{
    if (t == vir::Type::F32 && isnan(as_f32(bits)))
        return 0x7fc00000;
    if (t == vir::Type::F64 && isnan(as_f64(bits)))
        return 0x7ff8000000000000;
    return bits;
}

/* the operations whose NaN has no sign and payload of its own (7.4.2); fmin and fmax return
   an operand, fext keeps its operand's sign */
bool makes_nan(vir::Op op)
{
    switch (op) {
    case vir::Op::Fadd:
    case vir::Op::Fsub:
    case vir::Op::Fmul:
    case vir::Op::Fdiv:
    case vir::Op::Fsqrt:
    case vir::Op::Fma:
    case vir::Op::Ftrunc:
        return true;
    default:
        return false;
    }
}

/* v, of type t, is or holds a NaN other than nan_as_one()'s: one that no arithmetic made */
bool holds_other_nan(vir::Type t, const Value &v)
{
    if (!vir::type_is_vector(t))
        return nan_as_one(t, v.lo) != v.lo;
    for (uint32_t k = 0; k < lane_count(t); k++) {
        const uint64_t lane = lane_get(v, t, k);
        if (nan_as_one(vir::type_element(t), lane) != lane)
            return true;
    }
    return false;
}

bool Machine::floating(const vir::Insn *in, Value a, Value b, Value c, Value *r)
{
    if (in->type == vir::Type::F32)
        r->lo = from_f32(float_op<float>(in->op, as_f32(a.lo), as_f32(b.lo),
                                         as_f32(c.lo), in->flags));
    else
        r->lo = from_f64(float_op<double>(in->op, as_f64(a.lo), as_f64(b.lo),
                                          as_f64(c.lo), in->flags));
    return true;
}

bool Machine::vector(const vir::Insn *in, Value a, Value b, Value c, Value *r)
{
    vir::Type t = in->type;
    uint32_t n = lane_count(t), w = lane_bits(t);
    bool lanes_float = t == vir::Type::F32x4 || t == vir::Type::F64x2;

    if (!n && in->op != vir::Op::Vreduce && in->op != vir::Op::Vextract &&
        in->op != vir::Op::Vnarrow) {
        fail(vir::RunStatus::Unsupported, "vector type %s",
             vir::type_name_or_unknown(t));
        return false;
    }
    switch (in->op) {
    case vir::Op::Vshuffle: {
        const std::array<uint64_t, 5> bytes = {a.lo, a.hi, b.lo, b.hi, 0};
        *r = {};
        for (uint32_t k = 0; k < 16; k++) {
            const uint32_t from =
                f_->extra[in->c + k / 4] >> (k % 4 * 8) & 0xff;
            const uint64_t byte = bytes[from / 8] >> (from % 8 * 8) & 0xff;
            if (k < 8)
                r->lo |= byte << (8 * k);
            else
                r->hi |= byte << (8 * (k - 8));
        }
        return true;
    }
    case vir::Op::Vconst: {
        const uint32_t *words = f_->extra + in->a;
        r->lo = words[0] | static_cast<uint64_t>(words[1]) << 32;
        r->hi = words[2] | static_cast<uint64_t>(words[3]) << 32;
        return true;
    }
    case vir::Op::Vsplat:
        for (uint32_t i = 0; i < n; i++)
            lane_set(r, t, i, a.lo);
        return true;
    case vir::Op::Vseries:
        for (uint32_t i = 0; i < n; i++)
            lane_set(r, t, i, i);
        return true;
    case vir::Op::Vbitsel:
        r->lo = (a.lo & b.lo) | (~a.lo & c.lo);
        r->hi = (a.hi & b.hi) | (~a.hi & c.hi);
        return true;
    case vir::Op::Vrev:
        for (uint32_t i = 0; i < n; i++)
            lane_set(r, t, i, lane_get(a, t, n - 1 - i));
        return true;
    case vir::Op::Vinsert:
        *r = a;
        lane_set(r, t, in->c, b.lo);
        return true;
    case vir::Op::Vextract: {
        vir::Type vt = f_->insns[in->a].type;
        r->lo = lane_get(a, vt, in->b);
        return true;
    }
    case vir::Op::Vreduce: {
        vir::Type vt = f_->insns[in->a].type;
        uint64_t s = 0;
        for (uint32_t i = 0; i < lane_count(vt); i++)
            s += lane_get(a, vt, i);
        r->lo = truncate(s, t);
        return true;
    }
    case vir::Op::Vicmp:
    case vir::Op::Vfcmp: {
        vir::Type ot = f_->insns[in->a].type;
        for (uint32_t i = 0; i < n; i++) {
            uint64_t x = lane_get(a, ot, i), y = lane_get(b, ot, i);
            bool hit = false;
            if (in->op == vir::Op::Vicmp)
                hit = integer_compare(in->flags & 15, x, y, w);
            else if (w == 32)
                hit = float_compare(in->flags & 15, as_f32(x), as_f32(y));
            else
                hit = float_compare(in->flags & 15, as_f64(x), as_f64(y));
            uint64_t lane = 0;
            if (hit)
                lane = ~0ull;
            lane_set(r, t, i, lane);
        }
        return true;
    }
    case vir::Op::Vf2s:
        for (uint32_t i = 0; i < n; i++) {
            const double x = trunc(as_f32(lane_get(a, t, i)));

            if (!(x >= -2147483648.0 && x <= 2147483647.0)) { /* (or a NaN) */
                fail(vir::RunStatus::Ub, "vf2s of a value out of range");
                return false;
            }
            lane_set(r, t, i, static_cast<uint32_t>(static_cast<int32_t>(x)));
        }
        return true;
    case vir::Op::Vwiden:
        for (uint32_t i = 0; i < n; i++)
            lane_set(r, t, i, a.lo >> (8 * i) & 0xff);
        return true;
    case vir::Op::Vnarrow:
        for (uint32_t i = 0; i < 8; i++) {
            const int64_t x = sign_extend(lane_get(a, vir::Type::I16x8, i), 16);
            r->lo |= static_cast<uint64_t>(std::clamp<int64_t>(x, 0, 255))
                     << (8 * i);
        }
        return true;
    case vir::Op::Vs2f:
        for (uint32_t i = 0; i < n; i++) {
            int64_t x = sign_extend(lane_get(a, t, i), w);
            if (w == 32)
                lane_set(r, t, i, from_f32(static_cast<float>(x)));
            else
                lane_set(r, t, i, from_f64(static_cast<double>(x)));
        }
        return true;
    default:
        break;
    }
    for (uint32_t i = 0; i < n; i++) {
        uint64_t x = lane_get(a, t, i), y = lane_get(b, t, i), z = 0;

        if (lanes_float) {
            if (w == 32)
                z = from_f32(float_op<float>(in->op, as_f32(x), as_f32(y),
                                             as_f32(lane_get(c, t, i)),
                                             in->flags));
            else
                z = from_f64(float_op<double>(in->op, as_f64(x), as_f64(y),
                                              as_f64(lane_get(c, t, i)),
                                              in->flags));
        } else {
            switch (in->op) {
            case vir::Op::Add:
                z = x + y;
                break;
            case vir::Op::Sub:
                z = x - y;
                break;
            case vir::Op::Mul:
                z = x * y;
                break;
            case vir::Op::Umulhi:
                z = x * y >> w;
                break;
            case vir::Op::Lshr:
                z = 0;
                if (b.lo < w)
                    z = x >> b.lo;
                break;
            case vir::Op::Shl:
                z = x << (b.lo & (w - 1));
                break;
            case vir::Op::Ashr:
                z = static_cast<uint64_t>(sign_extend(x, w) >>
                                          (b.lo & (w - 1)));
                break;
            case vir::Op::Udiv:
                if (!y) {
                    fail(vir::RunStatus::Ub, "division by zero");
                    return false;
                }
                z = x / y;
                break;
            case vir::Op::And:
                z = x & y;
                break;
            case vir::Op::Or:
                z = x | y;
                break;
            case vir::Op::Xor:
                z = x ^ y;
                break;
            case vir::Op::Neg:
                z = 0 - x;
                break;
            case vir::Op::Not:
                z = ~x;
                break;
            default:
                fail(vir::RunStatus::Unsupported, "%s on %s",
                     vir::opcode_info(in->op).name, vir::type_name(t));
                return false;
            }
        }
        lane_set(r, t, i, z);
    }
    return true;
}

/* whether n bytes at once are a run to compare: they count as steps, 16 to one (a loop of big
   ones ends at the limit too) */
bool Machine::bulk_allowed(const char *name, uint64_t n)
{
    if (n > (1ull << 24)) {
        fail(vir::RunStatus::Unsupported, "%s of %llu bytes", name,
             static_cast<unsigned long long>(n));
        return false;
    }
    report_.steps += n / 16;
    if (report_.steps > options_.steps) {
        fail(vir::RunStatus::Timeout, "more than %llu steps",
             static_cast<unsigned long long>(options_.steps));
        return false;
    }
    return true;
}

bool Machine::copy_bytes(uint64_t to, uint64_t from, uint64_t n)
{
    if (!bulk_allowed("memcpy", n))
        return false;
    if (to != from && (to - from < n || from - to < n)) {
        fail(vir::RunStatus::Ub, "memcpy of overlapping ranges");
        return false;
    }
    if (!check(to, n) || !check(from, n))
        return false;
    for (uint64_t k = 0; k < n; k++) {
        uint8_t x = 0;
        if (!read(from + k, 1, &x) || !write(to + k, 1, &x))
            return false;
    }
    return true;
}

bool Machine::call(const vir::Insn *in, uint32_t id)
{
    if (host_)
        return call_program(in, id);
    const vir::Insn *callee = &f_->insns[in->a];
    uint32_t n = f_->extra[in->c];
    const uint32_t *args = f_->extra + in->c + 1;
    /* a pure or const call may be merged or dropped by a pass (9.6): its result depends on
       the callee and the arguments only, and it is not in the log */
    bool pure =
        in->flags & (vir::VirInsnFlagCallPure | vir::VirInsnFlagCallConst);
    common::Buffer line = {.p = nullptr};
    common::Buffer *log = &line;
    uint64_t h = mix(options_.seed);

    /* (a computed callee at a symbol's address is that symbol, as a direct one: a pass may
       fold the computation) */
    uint32_t named = callee->a;
    bool direct = callee->op == vir::Op::Symaddr && !callee->b && !callee->c;
    const bool library_type = in->type == vir::Type::I64 ||
                              in->type == vir::Type::Ptr ||
                              in->type == vir::Type::Void;
    for (uint32_t s = 0; !direct && u_ && s < u_->symbols.size(); s++)
        if (symbol_address(s, 0) == values_[in->a].lo) {
            named = s;
            direct = true;
        }
    std::string_view name;
    if (direct)
        name = called_name(named);
    /* (a checked one is the other: memory-calls leaves the check out where it cannot fail) */
    if (direct && n == 4 && library_type &&
        (name == "__memcpy_chk" || name == "__memmove_chk" ||
         name == "__memset_chk") &&
        values_[args[2]].lo <= values_[args[3]].lo) {
        name.remove_prefix(2);
        name.remove_suffix(4);
        n = 3;
    }
    /* (memcpy is run, not logged: memory-calls makes the call the instruction) */
    if (direct && n == 3 && library_type && name == "memmove") {
        const uint64_t to = values_[args[0]].lo, from = values_[args[1]].lo,
                       size = values_[args[2]].lo;
        values_[id] = {.lo = to};
        if (!bulk_allowed("memmove", size) || !check(to, size) ||
            !check(from, size))
            return false;
        for (uint64_t i = 0; i < size; i++) {
            const uint64_t k = to > from ? size - 1 - i : i;
            uint8_t x = 0;
            if (!read(from + k, 1, &x) || !write(to + k, 1, &x))
                return false;
        }
        return true;
    }
    if (direct && n == 3 && library_type && name == "memcpy") {
        const uint64_t to = values_[args[0]].lo;
        values_[id] = {.lo = to};
        return copy_bytes(to, values_[args[1]].lo, values_[args[2]].lo);
    }
    /* (nor memset: fill-loops makes the call of a loop) */
    if (direct && n == 3 && library_type && name == "memset") {
        const uint64_t to = values_[args[0]].lo, size = values_[args[2]].lo;
        const auto byte = static_cast<uint8_t>(values_[args[1]].lo);
        values_[id] = {.lo = to};
        if (!bulk_allowed("memset", size) || !check(to, size))
            return false;
        for (uint64_t k = 0; k < size; k++)
            if (!write(to + k, 1, &byte))
                return false;
        return true;
    }
    /* (nor these: math-calls computes them) */
    if (direct) {
        const vir::MathFunction *m =
            vir::math_function_find(name.data(), name.size());
        if (m && vir::math_call_fits(f_, *in, *m)) {
            if (options_.one_nan &&
                (m->operation == vir::MathFunction::Operation::Minimum ||
                 m->operation == vir::MathFunction::Operation::Maximum) &&
                is_extreme_open(m->type, values_[args[0]].lo,
                                values_[args[1]].lo)) {
                fail(vir::RunStatus::Unsupported,
                     "fmin or fmax of two zeros or two NaNs that differ");
                return false;
            }
            values_[id] =
                math_result(*m, values_[args[0]], values_[args[n - 1]]);
            if (options_.one_nan &&
                m->operation == vir::MathFunction::Operation::SquareRoot)
                values_[id].lo = nan_as_one(m->type, values_[id].lo);
            return true;
        }
        /* (and const-calls these) */
        const vir::RoundingFunction *r =
            vir::rounding_function_find(name.data(), name.size());
        if (r && in->type == r->type && n == 1 &&
            f_->insns[args[0]].type == r->type) {
            if (r->type == vir::Type::F32)
                values_[id] = {
                    .lo = from_f32(static_cast<float>(vir::number_round(
                        as_f32(values_[args[0]].lo), r->mode)))};
            else
                values_[id] = {.lo = from_f64(vir::number_round(
                                   as_f64(values_[args[0]].lo), r->mode))};
            return true;
        }
    }
    if (direct && n == 2 && library_power(name, *in, args, &values_[id]))
        return true;
    /* (the simplifier knows a literal's bytes, and so the result; the unit does not hold them) */
    if (direct && (name == "strcmp" || name == "strlen" || name == "memcmp"))
        for (uint32_t k = 0; k < n; k++)
            if (in_literal(values_[args[k]].lo))
                report_.literal = true;
    if (options_.runs_itself && direct && named == f_->symbol)
        return call_itself(in, id);
    if (!pure) {
        h = mix(h ^ ++calls_);
        log = log_;
    }
    report_.outside = true;
    common::buffer_string_append(log, "call ");
    if (direct) {
        common::buffer_format_append(
            log, "@%.*s(", static_cast<int>(name.size()), name.data());
        h = mix(h ^ name_hash(name));
    } else {
        common::buffer_format_append(
            log, "*0x%llx(",
            static_cast<unsigned long long>(values_[in->a].lo));
        h = mix(h ^ values_[in->a].lo);
    }
    for (uint32_t k = 0; k < n; k++) {
        if (k)
            common::buffer_string_append(log, ", ");
        vir::Type at = f_->insns[args[k]].type;
        Value v = values_[args[k]];

        /* a pointer argument is the callee's integer word (8.8): a pass may pass the pointer
           or its p2i, so both log as i64 */
        if (at == vir::Type::Ptr)
            at = vir::Type::I64;
        if (!k && options_.any_result_slot &&
            vir::group_kind(f_->extra[in->b + 1]) == vir::VirGroupSret &&
            in_frame(v.lo)) {
            common::buffer_string_append(log, "sret");
            continue;
        }
        if (vir::argument_is_word(f_, *in, k))
            v.lo = static_cast<uint32_t>(v.lo);

        value_log(log, at, v);
        if (vir::type_is_vector(at))
            h = mix(h ^ v.lo ^ mix(v.hi));
        else
            h = mix(h ^ truncate(v.lo, at));
    }
    common::buffer_string_append(log, ")");
    /* the results: the result group's pieces */
    const uint32_t *sig = f_->extra + in->b;
    uint32_t w0 = sig[1], pieces = 0;
    if (vir::group_kind(w0) == vir::VirGroupReg)
        pieces = vir::group_piece_count(w0);
    if (in->type == vir::Type::Multi) {
        uint64_t at = pool_add(pieces);
        for (uint32_t k = 0; k < pieces; k++) {
            uint32_t cls = vir::group_class(w0, k);
            Value v;
            v.lo = mix(h + k);
            v.hi = mix(h + k + 100);
            if (cls == vir::VirClassF32)
                v.lo = from_f32(static_cast<float>(v.lo & 0xffff));
            else if (cls == vir::VirClassF64)
                v.lo = from_f64(static_cast<double>(v.lo & 0xffff));
            pool_[at + k] = v;
        }
        values_[id].lo = at;
    } else if (in->type != vir::Type::Void) {
        Value v;
        v.lo = mix(h);
        v.hi = mix(h + 1);
        switch (in->type) {
        case vir::Type::Ptr:
            v.lo = RESULT_BASE + ((v.lo & 0xffff) << 28);
            break;
        case vir::Type::F32:
            v.lo = from_f32(static_cast<float>(v.lo & 0xffff));
            break;
        case vir::Type::F64:
            v.lo = from_f64(static_cast<double>(v.lo & 0xffff));
            break;
        case vir::Type::I32:
        case vir::Type::I64:
            if (v.hi & 1)
                v.lo &= 15;
            v.lo = truncate(v.lo, in->type);
            break;
        default:
            break;
        }
        values_[id] = v;
        common::buffer_string_append(log, " -> ");
        value_log(log, in->type, v);
    }
    common::buffer_string_append(log, "\n");
    free(line.p);
    return true;
}

/* a br's arguments to `to`'s parameters, all read before any is written */
bool Machine::jump(uint32_t to, const uint32_t *args)
{
    const vir::Block *b = &f_->blocks[to];
    uint32_t n = b->parameter_count;

    if (!n)
        return true;
    uint64_t at = pool_add(n);
    for (uint32_t k = 0; k < n; k++)
        pool_[at + k] = values_[args[k]];
    for (uint32_t k = 0; k < n; k++)
        values_[b->first + k] = pool_[at + k];
    pool_.resize(at);
    return true;
}

/* one instruction; false when the run stops (*next_block: the block a terminator goes to) */
bool Machine::step(const vir::Insn *in, uint32_t id, uint32_t *next_block)
{
    Value a, b, c, r;
    const vir::OpcodeInfo &oi = vir::opcode_info(in->op);
    auto operand = [&](uint32_t k, uint32_t v) {
        uint8_t kind = oi.operand_kinds[k];
        if (kind == vir::VirOperandKindNone || kind == vir::VirOperandKindImm ||
            kind == vir::VirOperandKindBlk || kind == vir::VirOperandKindExt ||
            kind == vir::VirOperandKindSig || kind == vir::VirOperandKindGrp ||
            kind == vir::VirOperandKindTpl || kind == vir::VirOperandKindSymref)
            return Value{};
        return values_[v];
    };

    if (vir::type_is_vector(in->type) && lane_bits(in->type) == 0 &&
        (in->type != vir::Type::I64x4 || !moves_wide_vector(in->op))) {
        fail(vir::RunStatus::Unsupported, "%s of %s", oi.name,
             vir::type_name(in->type));
        return false;
    }
    a = operand(0, in->a);
    b = operand(1, in->b);
    c = operand(2, in->c);
    switch (in->op) {
    case vir::Op::Load:
    case vir::Op::Store:
    case vir::Op::Aload:
    case vir::Op::Astore:
    case vir::Op::Axchg:
    case vir::Op::Axadd:
    case vir::Op::Acas:
    case vir::Op::Memset:
        /* (a bulk operation of no bytes touches nothing: no provenance to check) */
        if (in->op == vir::Op::Memset && !c.lo)
            break;
        if (!check_based(in->a, a.lo))
            return false;
        break;
    case vir::Op::Memcpy:
        if (c.lo && (!check_based(in->a, a.lo) || !check_based(in->b, b.lo)))
            return false;
        break;
    default:
        break;
    }
    switch (in->op) {
    case vir::Op::Nop:
    case vir::Op::Bparam:
    case vir::Op::Param:
    case vir::Op::Afence:
    case vir::Op::Barrier:
    case vir::Op::Hint:
    case vir::Op::Prefetch:
        return true;
    case vir::Op::Umulwide: {
        const common::UInt128 product =
            static_cast<common::UInt128>(a.lo) * b.lo;
        r.lo = pool_add(2);
        pool_[r.lo] = {};
        pool_[r.lo].lo = static_cast<uint64_t>(product);
        pool_[r.lo + 1] = {};
        pool_[r.lo + 1].lo = static_cast<uint64_t>(product >> 64);
        break;
    }
    case vir::Op::Addc:
        r.lo = truncate(a.lo + b.lo + (c.lo & 1), in->type);
        break;
    case vir::Op::Subb:
        r.lo = truncate(a.lo - b.lo - (c.lo & 1), in->type);
        break;
    case vir::Op::Carry: {
        const vir::Insn &sum = f_->insns[in->a];
        const uint64_t x = truncate(values_[sum.a].lo, sum.type),
                       y = truncate(values_[sum.b].lo, sum.type);
        uint64_t bit = 0;
        if (sum.op == vir::Op::Addc || sum.op == vir::Op::Subb)
            bit = values_[sum.c].lo & 1;
        if (sum.op == vir::Op::Sub || sum.op == vir::Op::Subb)
            r.lo = x < y || (bit && x == y);
        else
            r.lo = a.lo < x || (bit && a.lo == x);
        break;
    }
    case vir::Op::Proj:
        r = pool_[values_[in->a].lo + in->b];
        r.lo = truncate(r.lo, in->type);
        break;
    case vir::Op::Add:
    case vir::Op::Sub:
    case vir::Op::Mul:
    case vir::Op::And:
    case vir::Op::Or:
    case vir::Op::Xor:
    case vir::Op::Udiv:
    case vir::Op::Shl:
    case vir::Op::Lshr:
    case vir::Op::Ashr:
    case vir::Op::Umulhi:
    case vir::Op::Neg:
    case vir::Op::Not:
        if (vir::type_is_vector(in->type)) {
            if (!vector(in, a, b, c, &r))
                return false;
            break;
        }
        [[fallthrough]];
    case vir::Op::Sdiv:
    case vir::Op::Srem:
    case vir::Op::Urem:
    case vir::Op::Rotl:
    case vir::Op::Smulhi:
    case vir::Op::Clz:
    case vir::Op::Ctz:
    case vir::Op::Popcnt:
    case vir::Op::Bswap:
        if (!integer(in, a, b, &r))
            return false;
        break;
    case vir::Op::Isconst: /* (what is not known: constant-questions) */
        r.lo = 0;
        break;
    case vir::Op::Objsize:
        r.lo = UINT64_MAX;
        if (in->b & OBJECT_SIZE_LEAST)
            r.lo = 0;
        break;
    case vir::Op::Ext: {
        uint32_t w = 8u << vir::insn_width_log2(in->flags);
        if (in->flags & vir::VirInsnFlagMs)
            r.lo =
                truncate(static_cast<uint64_t>(sign_extend(a.lo, w)), in->type);
        else if (w < 64)
            r.lo = a.lo & ((1ull << w) - 1);
        else
            r.lo = a.lo;
        break;
    }
    case vir::Op::Trunc:
        r.lo = a.lo & 0xffffffffull;
        break;
    case vir::Op::Icmp: {
        vir::Type ot = f_->insns[in->a].type;
        if (ot == vir::Type::Ptr && (in->flags & 15) > 1)
            report_.addresses = true;
        r.lo = integer_compare(in->flags & 15, truncate(a.lo, ot),
                               truncate(b.lo, ot), int_bits(ot));
        break;
    }
    case vir::Op::Fcmp:
        if (f_->insns[in->a].type == vir::Type::F32)
            r.lo = float_compare(in->flags & 15, as_f32(a.lo), as_f32(b.lo));
        else
            r.lo = float_compare(in->flags & 15, as_f64(a.lo), as_f64(b.lo));
        break;
    case vir::Op::Select:
        if (truncate(a.lo, f_->insns[in->a].type))
            r = b;
        else
            r = c;
        break;
    case vir::Op::Fadd:
    case vir::Op::Fsub:
    case vir::Op::Fmul:
    case vir::Op::Fdiv:
    case vir::Op::Fmin:
    case vir::Op::Fmax:
    case vir::Op::Fneg:
    case vir::Op::Fabs:
    case vir::Op::Fsqrt:
    case vir::Op::Fround:
    case vir::Op::Fma:
        if (vir::type_is_vector(in->type)) {
            if (!vector(in, a, b, c, &r))
                return false;
        } else {
            floating(in, a, b, c, &r);
        }
        break;
    case vir::Op::Fext:
        r.lo = from_f64(static_cast<double>(as_f32(a.lo)));
        break;
    case vir::Op::Ftrunc:
        r.lo = from_f32(static_cast<float>(as_f64(a.lo)));
        break;
    case vir::Op::Hext: {
        double d = half_to_double(static_cast<uint32_t>(a.lo) & 0xffff);
        if (in->type == vir::Type::F32)
            r.lo = from_f32(static_cast<float>(d));
        else
            r.lo = from_f64(d);
        break;
    }
    case vir::Op::S2f:
    case vir::Op::U2f: {
        vir::Type ot = f_->insns[in->a].type;
        uint64_t x = truncate(a.lo, ot);
        if (in->op == vir::Op::S2f) {
            int64_t s = sign_extend(x, int_bits(ot));
            if (in->type == vir::Type::F32)
                r.lo = from_f32(static_cast<float>(s));
            else
                r.lo = from_f64(static_cast<double>(s));
        } else if (in->type == vir::Type::F32) {
            r.lo = from_f32(static_cast<float>(x));
        } else {
            r.lo = from_f64(static_cast<double>(x));
        }
        break;
    }
    case vir::Op::F2s:
    case vir::Op::F2u: {
        double d = 0.0;
        if (f_->insns[in->a].type == vir::Type::F32)
            d = as_f32(a.lo);
        else
            d = as_f64(a.lo);
        double t = trunc(d);
        bool wide = in->type == vir::Type::I64, in_range = false;
        if (in->op == vir::Op::F2s && wide)
            in_range = t >= -9223372036854775808.0 && t < 9223372036854775808.0;
        else if (in->op == vir::Op::F2s)
            in_range = t >= -2147483648.0 && t <= 2147483647.0;
        else if (wide)
            in_range = t > -1.0 && t < 18446744073709551616.0;
        else
            in_range = t > -1.0 && t < 4294967296.0;
        /* (x86-64's instruction gives this, and FunctionBuilder::convert to
           an unsigned type is made of two that count on it) */
        if (!in_range && host_ && wide && in->op == vir::Op::F2s) {
            r.lo = uint64_t{1} << 63;
            break;
        }
        if (!in_range) { /* (NaN compares false) */
            fail(vir::RunStatus::Ub, "%s of a value out of range", oi.name);
            return false;
        }
        if (in->op == vir::Op::F2s)
            r.lo = truncate(static_cast<uint64_t>(static_cast<int64_t>(t)),
                            in->type);
        else
            r.lo = static_cast<uint64_t>(t);
        break;
    }
    case vir::Op::Bitcast:
        r = a;
        r.lo = truncate(r.lo, in->type);
        if (!vir::type_is_vector(in->type))
            r.hi = 0;
        break;
    case vir::Op::Ptradd:
        r.lo = a.lo + b.lo;
        break;
    case vir::Op::Psub:
        /* the distance between two objects is where the interpreter put them */
        if (!based_on(in->a) || based_on(in->a) != based_on(in->b))
            report_.addresses = true;
        r.lo = a.lo - b.lo;
        break;
    case vir::Op::P2i:
        report_.addresses = true;
        r.lo = a.lo;
        break;
    case vir::Op::I2p:
        r.lo = a.lo;
        break;
    case vir::Op::Crc32c64: {
        auto crc = static_cast<uint32_t>(a.lo);
        uint32_t n = 1u << vir::insn_width_log2(in->flags);
        for (uint32_t k = 0; k < n; k++)
            crc = crc32c_byte(crc, static_cast<uint8_t>(b.lo >> (8 * k)));
        r.lo = crc;
        break;
    }
    case vir::Op::Load:
    case vir::Op::Aload: {
        uint32_t w = 1u << vir::insn_width_log2(in->flags);
        std::array<uint8_t, 32> bytes = {};
        if (vir::type_is_vector(in->type))
            w = vir::type_size(in->type);
        if (!read(a.lo, w, bytes.data()))
            return false;
        if (in->type != vir::Type::Ptr) {
            report_.addresses = report_.addresses || pointer_stores_full_;
            /* (ends in 128 bits: a range at the top of the space would wrap) */
            for (uint32_t k = 0; k < pointer_store_count_; k++)
                if (pointer_stores_[k] <
                        static_cast<common::UInt128>(a.lo) + w &&
                    a.lo < static_cast<common::UInt128>(pointer_stores_[k]) + 8)
                    report_.addresses = true;
        }
        memcpy(&r.lo, bytes.data(), 8);
        memcpy(&r.hi, bytes.data() + 8, 8);
        memcpy(r.top.data(), bytes.data() + 16, 16);
        if (w < 8) {
            r.lo &= (1ull << (8 * w)) - 1;
            if (in->flags & vir::VirInsnFlagMs)
                r.lo = static_cast<uint64_t>(sign_extend(r.lo, 8 * w));
        }
        if (!vir::type_is_vector(in->type)) {
            r.hi = 0;
            r.lo = truncate(r.lo, in->type);
        }
        if (in->op == vir::Op::Load && in->c) {
            const vir::LoadFacts facts = vir::load_facts(in->c);
            const uint64_t zeros = (uint64_t{1} << facts.zeros) - 1,
                           above = ~uint64_t{0} << facts.bits;
            if (r.lo & zeros || (facts.bits && r.lo & above)) {
                fail(vir::RunStatus::Ub, "a load of a value it says it is not");
                return false;
            }
        }
        if (in->flags & vir::VirInsnFlagVol) {
            common::buffer_string_append(log_, "volatile load.");
            log_decimal(log_, w);
            common::buffer_string_append(log_, " ");
            log_hex(log_, a.lo, 1);
            common::buffer_string_append(log_, " -> ");
            value_log(in->type, r);
            common::buffer_string_append(log_, "\n");
        }
        break;
    }
    case vir::Op::Store:
    case vir::Op::Astore: {
        uint32_t w = 1u << vir::insn_width_log2(in->flags);
        std::array<uint8_t, 32> bytes{};
        vir::Type vt = f_->insns[in->b].type;
        if (vir::type_is_vector(vt))
            w = vir::type_size(vt);
        memcpy(bytes.data(), &b.lo, 8);
        memcpy(bytes.data() + 8, &b.hi, 8);
        memcpy(bytes.data() + 16, b.top.data(), 16);
        if (!write(a.lo, w, bytes.data()))
            return false;
        if (vt != vir::Type::Ptr) {
            /* a pointer's eight bytes all overwritten: no longer a pointer */
            uint32_t n = 0;
            for (uint32_t k = 0; k < pointer_store_count_; k++)
                if (!(a.lo <= pointer_stores_[k] &&
                      static_cast<common::UInt128>(pointer_stores_[k]) + 8 <=
                          static_cast<common::UInt128>(a.lo) + w))
                    pointer_stores_[n++] = pointer_stores_[k];
            pointer_store_count_ = n;
        } else {
            if (pointer_store_count_ < pointer_stores_.size())
                pointer_stores_[pointer_store_count_++] = a.lo;
            else
                pointer_stores_full_ = true;
        }
        if (in->flags & vir::VirInsnFlagVol) {
            Value stored =
                b; /* (the bytes written: a narrow store's low bytes) */
            if (w < 8)
                stored.lo &= (1ull << (8 * w)) - 1;
            /* (a scalar is logged as an integer of the store's width: the same bytes from an
               i64, its truncation, a double or a pointer are the same store) */
            vir::Type logged = vt;
            if (!vir::type_is_vector(vt)) {
                logged = vir::Type::I64;
                if (w < 8)
                    logged = vir::Type::I32;
            }
            common::buffer_string_append(log_, "volatile store.");
            log_decimal(log_, w);
            common::buffer_string_append(log_, " ");
            log_hex(log_, a.lo, 1);
            common::buffer_string_append(log_, " ");
            value_log(logged, stored);
            common::buffer_string_append(log_, "\n");
        }
        return true;
    }
    case vir::Op::Axchg:
    case vir::Op::Axadd:
    case vir::Op::Acas: {
        uint32_t w = 1u << vir::insn_width_log2(in->flags);
        std::array<uint8_t, 8> bytes = {};
        uint64_t old = 0, now = 0;
        if (!read(a.lo, w, bytes.data()))
            return false;
        memcpy(&old, bytes.data(), 8);
        if (w < 8)
            old &= (1ull << (8 * w)) - 1;
        uint64_t mask = ~0ull;
        if (w < 8)
            mask = (1ull << (8 * w)) - 1;
        bool store = true;
        if (in->op == vir::Op::Axchg) {
            now = b.lo;
        } else if (in->op == vir::Op::Axadd) {
            now = old + b.lo;
        } else {
            /* acas: the expected value at the access's width; no store when it differs */
            now = c.lo;
            store = old == (b.lo & mask);
        }
        now &= mask;
        memcpy(bytes.data(), &now, 8);
        if (store && !write(a.lo, w, bytes.data()))
            return false;
        if (in->flags & vir::VirInsnFlagVol)
            rmw_log(in, a.lo, w, old, now, store);
        r.lo = truncate(old, in->type);
        break;
    }
    case vir::Op::Memcpy:
    case vir::Op::Memset: {
        uint64_t n = c.lo;
        if (in->op == vir::Op::Memcpy) {
            if (vir::is_volatile(*in)) {
                common::buffer_string_append(log_, "volatile memcpy ");
                log_hex(log_, a.lo, 1);
                common::buffer_string_append(log_, " ");
                log_hex(log_, b.lo, 1);
                common::buffer_string_append(log_, " ");
                log_decimal(log_, static_cast<uint32_t>(n));
                common::buffer_string_append(log_, "\n");
            }
            return copy_bytes(a.lo, b.lo, n);
        }
        if (!bulk_allowed(oi.name, n))
            return false;
        for (uint64_t k = 0; k < n; k++) {
            auto x = static_cast<uint8_t>(b.lo);
            if (!write(a.lo + k, 1, &x))
                return false;
        }
        return true;
    }
    case vir::Op::VaStart:
        if (host_)
            return start_list(a.lo);
        fail(vir::RunStatus::Unsupported, "%s", oi.name);
        return false;
    case vir::Op::Alloca:
        /* (a big one would overflow a real stack: not a value to compare) */
        if (allocas_ == alloca_sizes_.size() || a.lo > (1u << 20)) {
            fail(vir::RunStatus::Unsupported, "alloca of %llu bytes",
                 static_cast<unsigned long long>(a.lo));
            return false;
        }
        {
            /* the requested bytes (the rounding to 16 moves only the stack pointer); an area
           reused after a stackrestore starts unwritten again */
            uint64_t base =
                ALLOCA_BASE + (static_cast<uint64_t>(allocas_ + 1) << 32);
            for (uint64_t o = 0; o < a.lo; o += PAGE)
                if (Page *p = page(base + o, false))
                    p->written = {};
            alloca_sizes_[allocas_++] = a.lo;
            common::keep_max(allocas_high_, allocas_);
            r.lo = base;
            break;
        }
    case vir::Op::Stacksave:
        /* the number of live areas: what stackrestore goes back to */
        r.lo = ALLOCA_BASE + allocas_;
        break;
    case vir::Op::Stackrestore:
        if (a.lo >= ALLOCA_BASE && a.lo - ALLOCA_BASE <= allocas_)
            allocas_ = static_cast<uint32_t>(a.lo - ALLOCA_BASE);
        return true;
    case vir::Op::Tlsaddr:
        r.lo = symbol_address(in->a, 0) + (1ull << 27);
        break;
    case vir::Op::Call:
        if (!call(in, id))
            return false;
        if (in->flags & vir::VirInsnFlagCallNoreturn) {
            if (host_)
                fail(vir::RunStatus::Ub, "return of a noreturn function");
            common::buffer_string_append(log_, "noreturn\n");
            *next_block = vir::BLOCK_NONE;
            return false;
        }
        return true;
    case vir::Op::Invoke: /* (what is run here has no exceptions) */
        if (!host_) {
            fail(vir::RunStatus::Unsupported, "invoke");
            return false;
        }
        if (!call(in, id))
            return false;
        *next_block = f_->extra[in->c + 1 + f_->extra[in->c]];
        return true;
    case vir::Op::Vjoin:
        r = {.lo = a.lo, .hi = a.hi, .top = {b.lo, b.hi}};
        break;
    case vir::Op::Data:
        r.lo = data_address(f_->extra + in->a);
        break;
    case vir::Op::Vhalf:
        r = {.lo = a.lo, .hi = a.hi};
        if (in->b)
            r = {.lo = a.top[0], .hi = a.top[1]};
        break;
    case vir::Op::Vshuffle:
    case vir::Op::Vconst:
    case vir::Op::Vsplat:
    case vir::Op::Vseries:
    case vir::Op::Vicmp:
    case vir::Op::Vfcmp:
    case vir::Op::Vbitsel:
    case vir::Op::Vs2f:
    case vir::Op::Vf2s:
    case vir::Op::Vwiden:
    case vir::Op::Vnarrow:
    case vir::Op::Vrev:
    case vir::Op::Vreduce:
    case vir::Op::Vinsert:
    case vir::Op::Vextract:
        if (!vector(in, a, b, c, &r))
            return false;
        break;
    case vir::Op::Br:
        jump(in->a, f_->extra + in->c);
        *next_block = in->a;
        return true;
    case vir::Op::Brif:
        if (truncate(a.lo, f_->insns[in->a].type))
            *next_block = in->b;
        else
            *next_block = in->c;
        return true;
    case vir::Op::Switch:
        *next_block = vir::switch_target(f_, in, a.lo);
        return true;
    case vir::Op::Ibr: {
        uint32_t n = f_->extra[in->c];
        for (uint32_t k = 0; k < n; k++)
            if (LABEL_BASE + f_->extra[in->c + 1 + k] == a.lo) {
                *next_block = f_->extra[in->c + 1 + k];
                return true;
            }
        /* (a label of C is a symbol, and which block that is the function does not say: the same one each time, by
           the label's number, is enough to compare it before and after a pass) */
        constexpr std::string_view label_prefix = ".Ltmp.lbl.";
        for (uint32_t s = 0; n && u_ && s < u_->symbols.size(); s++) {
            const std::string_view name = u_->symbols[s].name;
            if (symbol_address(s, 0) != a.lo || !name.starts_with(label_prefix))
                continue;
            uint32_t number = 0;
            for (const char digit : name.substr(label_prefix.size()))
                number = number * 10 + static_cast<uint32_t>(digit - '0');
            *next_block = f_->extra[in->c + 1 + number % n];
            return true;
        }
        fail(vir::RunStatus::Ub, "ibr to an address it does not list");
        return false;
    }
    case vir::Op::Ret: {
        if (host_ || depth_) {
            at_ = id; /* (return_pieces reads it) */
            *next_block = vir::BLOCK_NONE;
            return false;
        }
        uint32_t n = f_->extra[in->c];
        common::buffer_string_append(log_, "ret");
        for (uint32_t k = 0; k < n; k++) {
            uint32_t v = f_->extra[in->c + 1 + k];
            Value returned = values_[v];
            if (in->flags & 3) /* (what the caller reads of it) */
                returned.lo &= (uint64_t{1} << 8 * (in->flags & 3)) - 1;
            common::buffer_string_append(log_, " ");
            value_log(f_->insns[v].type, returned);
        }
        common::buffer_string_append(log_, "\n");
        *next_block = vir::BLOCK_NONE;
        return false;
    }
    case vir::Op::Trap:
        if (host_ || (in->flags & vir::VirInsnFlagUnreachable)) {
            fail(vir::RunStatus::Ub, "trap");
            return false;
        }
        common::buffer_string_append(log_, "trap\n");
        *next_block = vir::BLOCK_NONE;
        return false;
    default:
        fail(vir::RunStatus::Unsupported, "%s", oi.name);
        return false;
    }
    if (options_.one_nan && makes_nan(in->op)) {
        /* (x * 1 may be x: whether the result is the one NaN or x's is open) */
        for (const uint32_t number : {in->a, in->b, in->c})
            if (number &&
                holds_other_nan(f_->insns[number].type, values_[number])) {
                fail(vir::RunStatus::Unsupported, "arithmetic on a NaN whose "
                                                  "bits are not arithmetic's");
                return false;
            }
        if (vir::type_is_vector(in->type))
            for (uint32_t k = 0; k < lane_count(in->type); k++)
                lane_set(&r, in->type, k,
                         nan_as_one(vir::type_element(in->type),
                                    lane_get(r, in->type, k)));
        else
            r.lo = nan_as_one(in->type, r.lo);
    }
    values_[id] = r;
    return true;
}

/* a volatile read-modify-write, in execution order: the old value, and what it stored (a
   failed acas stores nothing) */
void Machine::rmw_log(const vir::Insn *in, uint64_t addr, uint32_t w,
                      uint64_t old, uint64_t now, bool wrote)
{
    common::buffer_format_append(log_, "volatile %s.%u 0x%llx 0x%llx",
                                 vir::opcode_info(in->op).name, w,
                                 static_cast<unsigned long long>(addr),
                                 static_cast<unsigned long long>(old));
    if (wrote)
        common::buffer_format_append(log_, " -> 0x%llx\n",
                                     static_cast<unsigned long long>(now));
    else
        common::buffer_string_append(log_, " (no store)\n");
}

/* byte o of page p was written, and not with what was there at the start: a store of what was just
   loaded may be left out */
bool Machine::byte_changed(const Page &p, uint64_t o) const
{
    const auto before = static_cast<uint8_t>(
        unwritten_word(options_.seed, (p.base + o) & ~7ull) >> (o % 8 * 8));

    return (p.written[o / 64] >> (o % 64) & 1) && p.bytes[o] != before;
}

void Machine::memory_log()
{
    Page **outside =
        interpret_checked<Page *>(malloc((pages_.size() + 1) * sizeof(Page *)));
    uint32_t n = 0;

    for (const auto &page : pages_)
        if (!in_frame(page.first))
            outside[n++] = page.second;
    std::sort(outside, outside + n,
              [](const Page *x, const Page *y) { return x->base < y->base; });
    for (uint32_t i = 0; i < n; i++) {
        const Page *p = outside[i];
        for (uint64_t o = 0; o < PAGE;) {
            if (!byte_changed(*p, o)) {
                o++;
                continue;
            }
            common::buffer_string_append(log_, "mem ");
            log_hex(log_, p->base + o, 1);
            common::buffer_string_append(log_, ":");
            for (; o < PAGE && byte_changed(*p, o); o++) {
                std::array<char, 3> byte = {
                    ' ', "0123456789abcdef"[p->bytes[o] >> 4],
                    "0123456789abcdef"[p->bytes[o] & 15]};
                common::buffer_append(log_, byte.data(), 3);
            }
            common::buffer_string_append(log_, "\n");
        }
    }
    free(outside);
}

vir::RunReport Machine::run()
{
    report_.status = vir::RunStatus::Ok;
    for (uint32_t s = 0; s < f_->slot_count; s++)
        slot_number_count_ = std::max(slot_number_count_, slot_number(s) + 1);
    slot_of_number_ = interpret_checked<uint32_t>(malloc(
        (static_cast<size_t>(slot_number_count_) + 1) * sizeof(uint32_t)));
    std::fill_n(slot_of_number_, slot_number_count_, f_->slot_count);
    for (uint32_t s = 0; s < f_->slot_count; s++)
        slot_of_number_[slot_number(s)] = s;
    enter_activation();
    run_blocks();
    free(values_);
    values_ = nullptr;
    if (report_.status == vir::RunStatus::Ok)
        memory_log();
    return report_;
}

/* f_'s values, its constants and parameters set */
void Machine::enter_activation()
{
    values_ =
        interpret_checked<Value>(calloc(f_->insn_count + 1, sizeof *values_));
    for (uint32_t i = 0; i < f_->constant_count; i++)
        values_[i] = constant(&f_->insns[i]);
    /* the arguments first, so a run's log does not depend on where param is in block 0 */
    if (f_->block_count) {
        const vir::Block *b0 = &f_->blocks[0];
        for (uint32_t i = b0->first; i < b0->first + b0->insn_count; i++)
            if (f_->insns[i].op == vir::Op::Param) {
                const vir::Insn &in = f_->insns[i];
                const uint32_t passed = 8 * (in.flags & 3);
                values_[i] = argument(&in);
                /* (what a reference promises: an input that breaks it is made one that does not) */
                if (!host_ && in.type == vir::Type::Ptr) {
                    const uint64_t align = uint64_t{1}
                                           << vir::insn_align_log2(in.flags);
                    values_[i].lo &= ~(align - 1);
                    if ((in.flags & vir::VirInsnFlagNonnull) && !values_[i].lo)
                        values_[i].lo = align;
                }
                if (!passed)
                    continue;
                if (in.flags & vir::VirInsnFlagMs)
                    values_[i].lo = static_cast<uint64_t>(
                        sign_extend(values_[i].lo, passed));
                else
                    values_[i].lo &= (uint64_t{1} << passed) - 1;
            }
    }
}

/* f_ again, called by its instruction id */
bool Machine::call_itself(const vir::Insn *in, uint32_t id)
{
    /* (the interpreter's own stack) */
    constexpr uint32_t deepest = 200;
    const uint32_t n = f_->extra[in->c];
    const uint32_t *signature = f_->extra + in->b;
    bool is_plain = in->type != vir::Type::Multi &&
                    vir::group_kind(signature[1]) != vir::VirGroupSret;
    for (uint32_t k = 0; k < vir::signature_group_count(signature[0]); k++)
        is_plain = is_plain &&
                   vir::group_kind(signature[3 + 2 * k]) == vir::VirGroupReg;
    if (!is_plain) {
        fail(vir::RunStatus::Unsupported,
             "a call to itself with more than registers");
        return false;
    }
    if (depth_ + 1 >= deepest) {
        fail(vir::RunStatus::Timeout, "calls nested more than %u deep",
             deepest);
        return false;
    }
    Value *values = values_;
    const Value *outer_arguments = arguments_;
    const uint32_t block = block_, at = at_, pool_count = pool_.size(),
                   allocas = allocas_;
    auto *arguments =
        interpret_checked<Value>(calloc(size_t{n} + 1, sizeof(Value)));
    for (uint32_t k = 0; k < n; k++)
        arguments[k] = values_[f_->extra[in->c + 1 + k]];

    arguments_ = arguments;
    depth_++;
    common::keep_max(activations_, depth_ + 1);
    /* (its slots may hold what an earlier activation as deep wrote) */
    for (uint32_t s = 0; s < f_->slot_count; s++)
        for (uint64_t o = 0; o < f_->slot[s].size; o += PAGE)
            if (Page *p = page(SLOT_BASE + o +
                                   ((slot_number(s) +
                                     uint64_t{depth_} * slot_number_count_)
                                    << 32),
                               false))
                p->written = {};
    enter_activation();
    run_blocks();
    const vir::Insn &last = f_->insns[at_];
    Value returned = {};
    const bool is_returned = !stopped_ && last.op == vir::Op::Ret;
    if (is_returned && f_->extra[last.c]) {
        returned = values_[f_->extra[last.c + 1]];
        if (last.flags & 3) /* (what the caller reads of it) */
            returned.lo &= (uint64_t{1} << 8 * (last.flags & 3)) - 1;
    }
    free(values_);
    free(arguments);
    values_ = values;
    arguments_ = outer_arguments;
    depth_--;
    block_ = block;
    at_ = at;
    pool_.resize(pool_count);
    allocas_ = allocas;
    if (in->type != vir::Type::Void)
        values_[id] = returned;
    return is_returned; /* (else a trap ended the run) */
}

/* f_'s blocks from its first, to where it returns or stops */
void Machine::run_blocks()
{
    uint32_t block = 0;
    while (block != vir::BLOCK_NONE && block < f_->block_count && !stopped_) {
        const vir::Block *bk = &f_->blocks[block];
        uint32_t next = vir::BLOCK_NONE;

        block_ = block;
        if (options_.block_visits)
            options_.block_visits[block]++;
        for (uint32_t i = bk->first + bk->parameter_count;
             i < bk->first + bk->insn_count; i++) {
            at_ = i;
            if (++report_.steps > options_.steps) {
                fail(vir::RunStatus::Timeout, "more than %llu steps",
                     static_cast<unsigned long long>(options_.steps));
                break;
            }
            if (!step(&f_->insns[i], i, &next)) {
                if (!stopped_)
                    next = vir::BLOCK_NONE;
                break;
            }
        }
        block = next;
        if (block == vir::BLOCK_NONE)
            break;
    }
}

/* ---------------- a program's run ---------------- */

/* the number of symbol's object, which is made if it has none */
uint32_t Machine::object_of(uint32_t symbol)
{
    for (uint32_t k = 0; k < objects_.size(); k++)
        if (objects_[k].symbol == symbol)
            return k;
    objects_.push_back({.symbol = symbol, .is_loaded = false, .size = 0});
    return objects_.size() - 1;
}

void Machine::load_object(uint32_t k)
{
    RunData data{};
    objects_[k].is_loaded = true;
    if (!host_->data(host_->context, objects_[k].symbol, &data))
        return;
    objects_[k].size = data.size;
    const uint64_t base = symbol_address(objects_[k].symbol, 0);
    for (uint64_t i = 0; i < data.size; i++)
        byte_write(base + i, data.bytes[i]);
    for (uint32_t i = 0; i < data.address_count; i++) {
        const RunAddress &a = data.addresses[i];
        const uint64_t v = symbol_address(a.symbol, a.addend);
        for (uint32_t n = 0; n < 8; n++)
            byte_write(base + a.offset + n, static_cast<uint8_t>(v >> (8 * n)));
    }
}

/* n bytes at addr are a live slot's, the result's or a symbol's */
bool Machine::check_program(uint64_t addr, uint64_t n)
{
    if (addr >= SLOT_BASE && addr < stack_ && n <= stack_ - addr)
        return true;
    if (addr >= RESULT_BASE && addr - RESULT_BASE < result_size_ &&
        n <= result_size_ - (addr - RESULT_BASE))
        return true;
    if (const Block *block = block_at(addr)) {
        const uint64_t offset = addr & UINT32_MAX;
        if (!block->is_gone && offset <= block->size &&
            n <= block->size - offset)
            return true;
    }
    if (addr >= SYMBOL_BASE && (addr - SYMBOL_BASE) >> 28 < objects_.size()) {
        const auto k = static_cast<uint32_t>((addr - SYMBOL_BASE) >> 28);
        const uint64_t offset = addr & 0xfffffff;
        if (!objects_[k].is_loaded)
            load_object(k);
        if (offset < objects_[k].size && n <= objects_[k].size - offset)
            return true;
    }
    fail(vir::RunStatus::Ub, "access of %llu bytes at 0x%llx, in no object",
         static_cast<unsigned long long>(n),
         static_cast<unsigned long long>(addr));
    return false;
}

/* f_'s values, its constants and parameters set, and its slots */
void Machine::enter_frame()
{
    slot_addresses_ = interpret_checked<uint64_t>(
        malloc((static_cast<size_t>(f_->slot_count) + 1) * sizeof(uint64_t)));
    for (uint32_t s = 0; s < f_->slot_count; s++) {
        const uint64_t align = std::max<uint64_t>(f_->slot[s].align, 16);
        stack_ = common::align_up_power(stack_, align);
        slot_addresses_[s] = stack_;
        stack_ += f_->slot[s].size;
    }
    values_ =
        interpret_checked<Value>(calloc(f_->insn_count + 1, sizeof *values_));
    for (uint32_t i = 0; i < f_->constant_count; i++)
        values_[i] = constant(&f_->insns[i]);
    if (!f_->block_count)
        return;
    const vir::Block &first = f_->blocks[0];
    for (uint32_t i = first.first; i < first.first + first.insn_count; i++)
        if (f_->insns[i].op == vir::Op::Param)
            values_[i] = argument(&f_->insns[i]);
}

/* the unnamed arguments of the call `in` of caller's in memory, behind the
   frame's slots */
bool Machine::pass_unnamed(const vir::Function &caller, const vir::Insn *in)
{
    const uint32_t *signature = caller.extra + in->b;
    const uint32_t groups = vir::signature_group_count(signature[0]);
    uint32_t count = 0;
    for (uint32_t k = 0; k < groups; k++) {
        const uint32_t group = signature[3 + 2 * k];
        if (!(vir::group_flags(group) & vir::GROUP_UNNAMED))
            continue;
        count++;
        if (vir::group_kind(group) != vir::VirGroupReg ||
            vir::group_piece_count(group) != 1) {
            fail(vir::RunStatus::Unsupported,
                 "an unnamed argument of more than one register");
            return false;
        }
    }
    unnamed_ = common::align_up_power(stack_, uint64_t{16});
    stack_ = unnamed_ + uint64_t{8} * count;
    const uint32_t first = caller.extra[in->c] - count;
    for (uint32_t k = 0; k < count; k++)
        for (uint32_t i = 0; i < 8; i++)
            byte_write(
                unnamed_ + uint64_t{8} * k + i,
                static_cast<uint8_t>(arguments_[first + k].lo >> (8 * i)));
    /* (what is read behind the last is in no frame) */
    stack_ += 16;
    return true;
}

/* va_start: every register's area is used up, so va_arg finds all of them in
   memory */
bool Machine::start_list(uint64_t list)
{
    std::array<uint64_t, 4> words = {unnamed_, 0, 0, 0};
    uint64_t size = 8;
    if (f_->target == vir::Target::A64Linux) {
        size = 32;
    } else if (f_->target == vir::Target::X8664linux &&
               !vir::signature_is_ms(f_->extra[f_->signature])) {
        /* (gp_offset 48, fp_offset 176) */
        words = {uint64_t{176} << 32 | 48, unnamed_, 0, 0};
        size = 24;
    }
    if (!check(list, size))
        return false;
    for (uint64_t i = 0; i < size; i++)
        byte_write(list + i, static_cast<uint8_t>(words[i / 8] >> (i % 8 * 8)));
    return true;
}

/* the values of ret `in`, one after the other in pool_ */
uint32_t Machine::return_pieces(const vir::Insn *in)
{
    const uint32_t n = f_->extra[in->c];
    const uint64_t at = pool_add(n);
    for (uint32_t k = 0; k < n; k++)
        pool_[at + k] = values_[f_->extra[in->c + 1 + k]];
    return static_cast<uint32_t>(at);
}

/* where f's instruction `at` is from (location_add); 0: nothing says */
static uint32_t source_of(const vir::Function &f, uint32_t at)
{
    uint32_t found = 0;
    for (uint32_t i = 0; i < f.location_count && f.locations[i].first <= at;
         i++)
        found = f.locations[i].source_location;
    return found;
}

/* runs called in a frame of its own; the result is id's value, for the call `in` of the caller's (null:
   none) */
bool Machine::call_function(const vir::Function *called, const vir::Insn *in,
                            const Value *arguments, uint32_t id)
{
    /* (the interpreter's own stack: a frame of it is small) */
    constexpr uint32_t deepest = 2000;
    if (depth_ >= deepest) {
        fail(vir::RunStatus::Ub, "calls nested more than %u deep", deepest);
        return false;
    }
    /* (a copy: the host's functions may move when it makes another) */
    const vir::Function copy = *called;
    const vir::Function *f = f_;
    Value *values = values_;
    uint64_t *slot_addresses = slot_addresses_;
    const uint64_t stack = stack_;
    const uint32_t block = block_, at = at_, pool_count = pool_.size();
    const Value *outer_arguments = arguments_;
    const uint64_t unnamed = unnamed_;

    depth_++;
    f_ = &copy;
    arguments_ = arguments;
    enter_frame();
    if (!(copy.flags & vir::VirFunctionFlagVariadic) || !in ||
        pass_unnamed(*f, in))
        run_blocks();
    if (depth_ == 1 && !stopped_ && !finish_program())
        fail(vir::RunStatus::Unsupported, "a result that has no symbols");
    uint32_t returned = 0, piece_count = 0;
    if (stopped_ && depth_ <= report_.stopped_at.size())
        report_.stopped_at[depth_ - 1] = source_of(copy, at_);
    if (!stopped_) {
        const vir::Insn *ret = &copy.insns[at_];
        piece_count = copy.extra[ret->c];
        returned = return_pieces(ret);
    }
    free(values_);
    free(slot_addresses_);
    f_ = f;
    values_ = values;
    slot_addresses_ = slot_addresses;
    stack_ = stack;
    unnamed_ = unnamed;
    block_ = block;
    at_ = at;
    arguments_ = outer_arguments;
    depth_--;
    if (stopped_)
        return false;
    if (!in || in->type == vir::Type::Void || !piece_count) {
        pool_.resize(pool_count);
        return true;
    }
    if (in->type == vir::Type::Multi) {
        /* (they stay in the pool as long as the caller's frame does) */
        values_[id] = {.lo = returned};
        return true;
    }
    values_[id] = pool_[returned];
    if (!vir::type_is_vector(in->type))
        values_[id].lo = truncate(values_[id].lo, in->type);
    pool_.resize(pool_count);
    return true;
}

bool Machine::move_bytes(uint64_t to, uint64_t from, uint64_t n)
{
    if (!bulk_allowed("memmove", n) || !check(to, n) || !check(from, n))
        return false;
    for (uint64_t i = 0; i < n; i++) {
        uint64_t k = i;
        if (to > from)
            k = n - 1 - i;
        byte_write(to + k, byte_read(from + k));
    }
    return true;
}

/* the C library's functions that round, and fma: whether it is one of them */
static bool round_library(std::string_view name, const Value *a, uint32_t n,
                          Value &made)
{
    struct Row {
        std::string_view name;
        double (*wide)(double);
        float (*single)(float);
    };
    static constexpr auto rows = std::to_array<Row>({
        {.name = "floor", .wide = floor, .single = floorf},
        {.name = "ceil", .wide = ceil, .single = ceilf},
        {.name = "trunc", .wide = trunc, .single = truncf},
        {.name = "round", .wide = round, .single = roundf},
        {.name = "rint", .wide = rint, .single = rintf},
    });
    if (n == 3 && name == "fma") {
        made.lo =
            from_f64(fused(as_f64(a[0].lo), as_f64(a[1].lo), as_f64(a[2].lo)));
        return true;
    }
    if (n == 3 && name == "fmaf") {
        made.lo =
            from_f32(fused(as_f32(a[0].lo), as_f32(a[1].lo), as_f32(a[2].lo)));
        return true;
    }
    if (n != 1 || name.empty())
        return false;
    const std::string_view short_name = name.substr(0, name.size() - 1);
    for (const Row &row : rows) {
        if (name == row.name)
            made.lo = from_f64(row.wide(as_f64(a[0].lo)));
        else if (name.back() == 'f' && short_name == row.name)
            made.lo = from_f32(row.single(as_f32(a[0].lo)));
        else
            continue;
        return true;
    }
    return false;
}

Machine::Block *Machine::block_at(uint64_t address)
{
    const uint64_t number = (address - HEAP_BASE) >> 32;
    if (address < HEAP_BASE || number >= heap_.size())
        return nullptr;
    return &heap_[static_cast<uint32_t>(number)];
}

/* Rust's allocator at compile time; false: the run is over */
bool Machine::call_heap(std::string_view name, const Value *a, uint32_t n,
                        uint32_t id)
{
    if (n == 2 && name == "const_allocate") {
        constexpr uint32_t most = 1u << 20;
        if (!std::has_single_bit(a[1].lo) && (a[0].lo || a[1].lo)) {
            fail(vir::RunStatus::Ub, "invalid align passed to const_allocate");
            return false;
        }
        if (heap_.size() >= most || a[0].lo > UINT32_MAX) {
            fail(vir::RunStatus::Unsupported, "an allocation of %llu bytes",
                 static_cast<unsigned long long>(a[0].lo));
            return false;
        }
        values_[id] = {.lo = HEAP_BASE + (uint64_t{heap_.size()} << 32)};
        heap_.push_back({.size = a[0].lo,
                         .align = static_cast<uint32_t>(a[1].lo),
                         .is_gone = false,
                         .is_global = false});
        return true;
    }
    /* (another constant's block is data by now, and stays) */
    if (n == 3 && place(a[0].lo).kind == vir::RunPlace::Kind::Symbol)
        return true;
    Block *block = nullptr;
    if (n && !(a[0].lo & UINT32_MAX))
        block = block_at(a[0].lo);
    if (!block || block->is_gone || block->is_global) {
        fail(vir::RunStatus::Ub, "%.*s of what is no allocation",
             static_cast<int>(name.size()), name.data());
        return false;
    }
    if (name == "const_make_global") {
        block->is_global = true;
        values_[id] = a[0];
        return true;
    }
    if (n != 3 || block->size != a[1].lo || block->align != a[2].lo) {
        fail(vir::RunStatus::Ub, "const_deallocate with another layout");
        return false;
    }
    block->is_gone = true;
    return true;
}

/* the runtime's conversions between a float and 128 bits: whether it is one of
   them; is_wide: made is the two halves of an integer */
static bool convert_library(std::string_view name, const Value *a, uint32_t n,
                            std::array<Value, 2> &made, bool &is_wide)
{
    is_wide = false;
    const bool from_unsigned = name.starts_with("__floatunti");
    if (n == 2 && (from_unsigned || name.starts_with("__floatti"))) {
        const auto x = static_cast<common::UInt128>(a[1].lo) << 64 | a[0].lo;
        const auto sx = static_cast<common::Int128>(x);
        if (name.ends_with("sf") && from_unsigned)
            made[0].lo = from_f32(static_cast<float>(x));
        else if (name.ends_with("sf"))
            made[0].lo = from_f32(static_cast<float>(sx));
        else if (name.ends_with("df") && from_unsigned)
            made[0].lo = from_f64(static_cast<double>(x));
        else if (name.ends_with("df"))
            made[0].lo = from_f64(static_cast<double>(sx));
        else
            return false;
        return true;
    }
    const bool is_single = name == "__fixsfti" || name == "__fixunssfti";
    const bool to_unsigned = name == "__fixunssfti" || name == "__fixunsdfti";
    if (n != 1 || (!is_single && !to_unsigned && name != "__fixdfti"))
        return false;
    double from = as_f64(a[0].lo);
    if (is_single)
        from = static_cast<double>(as_f32(a[0].lo));
    /* (the nearest there is, as the runtime's give it) */
    const double end = 0x1p127;
    common::UInt128 x = 0;
    if (to_unsigned && from >= 0x1p128)
        x = ~common::UInt128{0};
    else if (to_unsigned && from > 0)
        x = static_cast<common::UInt128>(from);
    else if (!to_unsigned && from >= end)
        x = ~(common::UInt128{1} << 127);
    else if (!to_unsigned && from <= -end)
        x = common::UInt128{1} << 127;
    else if (!to_unsigned && from == from)
        x = static_cast<common::UInt128>(static_cast<common::Int128>(from));
    made[0].lo = static_cast<uint64_t>(x);
    made[1].lo = static_cast<uint64_t>(x >> 64);
    is_wide = true;
    return true;
}

/* a function no one has the body of: those that only copy, compare, divide,
   convert or round */
bool Machine::call_library(std::string_view name, const Value *a, uint32_t n,
                           uint32_t id)
{
    if (n == 3 && (name == "memcpy" || name == "memmove")) {
        values_[id] = a[0];
        return move_bytes(a[0].lo, a[1].lo, a[2].lo);
    }
    if (n == 3 && name == "memset") {
        values_[id] = a[0];
        if (!bulk_allowed("memset", a[2].lo) || !check(a[0].lo, a[2].lo))
            return false;
        for (uint64_t i = 0; i < a[2].lo; i++)
            byte_write(a[0].lo + i, static_cast<uint8_t>(a[1].lo));
        return true;
    }
    if (n == 3 && (name == "memcmp" || name == "bcmp")) {
        if (!bulk_allowed("memcmp", a[2].lo) || !check(a[0].lo, a[2].lo) ||
            !check(a[1].lo, a[2].lo))
            return false;
        values_[id] = {};
        for (uint64_t i = 0; i < a[2].lo && !values_[id].lo; i++)
            values_[id].lo = static_cast<uint32_t>(byte_read(a[0].lo + i) -
                                                   byte_read(a[1].lo + i));
        return true;
    }
    if (name == "const_allocate" || name == "const_deallocate" ||
        name == "const_make_global")
        return call_heap(name, a, n, id);
    Value rounded = {};
    if (round_library(name, a, n, rounded)) {
        values_[id] = rounded;
        return true;
    }
    std::array<Value, 2> converted = {};
    bool is_wide = false;
    if (convert_library(name, a, n, converted, is_wide)) {
        values_[id] = converted[0];
        if (is_wide) {
            const uint64_t at = pool_add(2);
            pool_[at] = converted[0];
            pool_[at + 1] = converted[1];
            values_[id] = {.lo = at};
        }
        return true;
    }
    const bool is_signed = name == "__divti3" || name == "__modti3";
    const bool is_remainder = name == "__umodti3" || name == "__modti3";
    if (n == 4 && (is_signed || is_remainder || name == "__udivti3")) {
        const auto x = static_cast<common::UInt128>(a[1].lo) << 64 | a[0].lo;
        const auto y = static_cast<common::UInt128>(a[3].lo) << 64 | a[2].lo;
        common::UInt128 q = 0, r = 0;
        if (!y || (is_signed && !~y && x == common::UInt128{1} << 127)) {
            fail(vir::RunStatus::Ub, "%.*s of these",
                 static_cast<int>(name.size()), name.data());
            return false;
        }
        if (is_signed) {
            const auto sx = static_cast<common::Int128>(x);
            const auto sy = static_cast<common::Int128>(y);
            q = static_cast<common::UInt128>(sx / sy);
            r = static_cast<common::UInt128>(sx % sy);
        } else {
            q = x / y;
            r = x % y;
        }
        if (is_remainder)
            q = r;
        const uint64_t at = pool_add(2);
        pool_[at] = {.lo = static_cast<uint64_t>(q)};
        pool_[at + 1] = {.lo = static_cast<uint64_t>(q >> 64)};
        values_[id] = {.lo = at};
        return true;
    }
    fail(vir::RunStatus::Unsupported, "call of %.*s",
         static_cast<int>(name.size()), name.data());
    return false;
}

bool Machine::call_program(const vir::Insn *in, uint32_t id)
{
    const uint64_t address = values_[in->a].lo;
    const uint32_t n = f_->extra[in->c];
    const uint64_t number = (address - SYMBOL_BASE) >> 28;
    if (address < SYMBOL_BASE || number >= objects_.size() ||
        (address & 0xfffffff)) {
        fail(vir::RunStatus::Ub, "call of no function");
        return false;
    }
    auto *arguments =
        interpret_checked<Value>(calloc(size_t{n} + 1, sizeof(Value)));
    for (uint32_t k = 0; k < n; k++)
        arguments[k] = values_[f_->extra[in->c + 1 + k]];
    const uint32_t symbol = objects_[number].symbol;
    bool goes_on = false;
    if (const vir::Function *f = host_->function(host_->context, symbol))
        goes_on = call_function(f, in, arguments, id);
    else
        goes_on =
            call_library(host_->name(host_->context, symbol), arguments, n, id);
    free(arguments);
    return goes_on;
}

vir::RunPlace Machine::place(uint64_t address)
{
    if (address >= SYMBOL_BASE &&
        (address - SYMBOL_BASE) >> symbol_bits < objects_.size())
        return {.kind = vir::RunPlace::Kind::Symbol,
                .symbol =
                    objects_[(address - SYMBOL_BASE) >> symbol_bits].symbol,
                .offset = address & (most_symbol_bytes - 1),
                .size = 0};
    if (const Block *block = block_at(address)) {
        vir::RunPlace found{
            .kind = vir::RunPlace::Kind::Lost,
            .symbol = static_cast<uint32_t>((address - HEAP_BASE) >> 32),
            .offset = address & UINT32_MAX,
            .size = block->size,
            .align = block->align};
        if (block->is_global && !block->is_gone)
            found.kind = vir::RunPlace::Kind::Heap;
        return found;
    }
    for (uint32_t s = 0; s < f_->slot_count; s++)
        if (address >= slot_addresses_[s] &&
            address - slot_addresses_[s] < f_->slot[s].size)
            return {.kind = vir::RunPlace::Kind::Frame,
                    .symbol = 0,
                    .offset = address - slot_addresses_[s],
                    .size = f_->slot[s].size};
    if ((address >= SLOT_BASE && address < SLOT_BASE + (1ull << 48)) ||
        (address >= RESULT_BASE && address < RESULT_BASE + result_size_))
        return {.kind = vir::RunPlace::Kind::Gone,
                .symbol = 0,
                .offset = 0,
                .size = 0};
    return {
        .kind = vir::RunPlace::Kind::None, .symbol = 0, .offset = 0, .size = 0};
}

bool Machine::copy_out(uint64_t address, uint64_t size, uint8_t *bytes)
{
    if (!check_program(address, size))
        return false;
    for (uint64_t i = 0; i < size; i++)
        bytes[i] = byte_read(address + i);
    return true;
}

/* an address in an object this large would be one in the next */
bool Machine::has_large_object()
{
    bool found = false;
    for (auto &object : objects_)
        found = found ||
                host_->size(host_->context, object.symbol) >= most_symbol_bytes;
    return found;
}

/* the first function has returned: its result goes out */
bool Machine::finish_program()
{
    if (has_large_object() ||
        (result_size_ && !copy_out(RESULT_BASE, result_size_, result_)))
        return false;
    const vir::RunMemory memory{
        .run = this,
        .place =
            [](void *run, uint64_t address) {
                return static_cast<Machine *>(run)->place(address);
            },
        .copy =
            [](void *run, uint64_t address, uint64_t size, uint8_t *bytes) {
                return static_cast<Machine *>(run)->copy_out(address, size,
                                                             bytes);
            }};
    return host_->finish(host_->context, memory);
}

vir::RunReport Machine::run_program(const RunHost &host, uint8_t *result,
                                    uint64_t result_size)
{
    host_ = &host;
    result_ = result;
    result_size_ = result_size;
    report_.status = vir::RunStatus::Ok;
    const Value to = {.lo = RESULT_BASE};
    call_function(f_, nullptr, &to, 0);
    return report_;
}

} // namespace

const char *run_status_name(vir::RunStatus s)
{
    switch (s) {
    case vir::RunStatus::Ok:
        return "ok";
    case vir::RunStatus::Ub:
        return "ub";
    case vir::RunStatus::Unsupported:
        return "unsupported";
    default:
        return "timeout";
    }
}

vir::RunReport run(const vir::Function *f, const vir::Unit *u,
                   const vir::RunOptions &options, common::Buffer *log)
{
    Machine m(f, u, options, log);
    return m.run();
}

vir::RunReport run_program(const vir::Function *f, const RunHost &host,
                           uint64_t steps, uint8_t *result,
                           uint64_t result_size)
{
    const vir::RunOptions options{
        .unwritten_zero = true, .steps = steps, .check_based = false};
    common::Buffer log = {.p = nullptr};
    Machine m(f, nullptr, options, &log);
    const vir::RunReport report = m.run_program(host, result, result_size);
    free(log.p);
    return report;
}

} // namespace vir
