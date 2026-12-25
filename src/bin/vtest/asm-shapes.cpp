/*
 * The generator behind `vtest --gen asm-shapes` and `vtest asm-random`: random C functions
 * around inline asm statements, with the answers computed here (doc/PLAN-invariants.md IV4).
 *
 * A function keeps 2-14 variables (8 to 64 bits, or a double in a vector register) alive across
 * the iterations of a loop; its statements are asms, calls, arithmetic, ifs and inner loops.  An
 * asm has 1-10 outputs (=r, =&r, +r, +&r, tied to an input, =m, +m, =x, a fixed register by letter
 * or by a register variable), up to 5 inputs (r, i, m, rm, x, fixed), clobbers it really
 * overwrites, sometimes a goto label; its outputs go to live variables or to temporaries, some
 * unused, some read only after a call.
 *
 * What makes a wrong allocation visible: a body is a list of operations on operands, obeying
 * GCC's rule and no more: it first writes the early-clobber outputs while inputs are still to
 * be read, then reads every input (the sweep), and only then writes the outputs without '&',
 * the first of which may read inputs in the instruction that writes it.  So an output sharing a
 * register it may not share changes a result, and one it may share does not.  The bits of a
 * register above a narrow operand are garbage in both directions: a body extends what it reads
 * and leaves them set in what it writes.
 *
 * The answers come from interpret(), which runs the same statement list on plain integers: no
 * compiler is the oracle, and clang and gcc agreeing with it checks the generator.
 */
#include "asm-shapes.h"
#include <algorithm>
#include <array>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

/* splitmix64 */
struct Random {
    uint64_t state = 0;
    uint64_t next()
    {
        uint64_t z = (state += 0x9e3779b97f4a7c15ULL);
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
        return z ^ (z >> 31);
    }
    int below(int n)
    {
        return static_cast<int>(next() % static_cast<uint64_t>(n));
    }
    int between(int low, int high)
    {
        return low + below(high - low + 1);
    }
    bool chance(int percent)
    {
        return below(100) < percent;
    }
};

enum class VariableKind {
    Integer,  /* vN */
    Vector,   /* vN, a double whose bits are the value */
    Cell,     /* cN, a 64-bit local whose address is taken */
    Index,    /* i, the loop's counter: read only */
    Temporary /* tN, an asm's output, declared beside it */
};

struct Variable {
    VariableKind kind = VariableKind::Integer;
    int bits = 64;
    bool aligned =
        false; /* a Cell on a 64-byte boundary: the frame is realigned */
    bool vector = false; /* a Temporary may be one too */
};

enum class OperandKind {
    Register,
    Vector,
    Memory,
    RegisterOrMemory,
    Immediate
};

constexpr int memory_words = 8;

struct Operand {
    OperandKind kind = OperandKind::Register;
    bool output = false;
    bool early = false; /* & */
    bool reads = false; /* an output with a value on entry: + or tied */
    bool tied = false;  /* ... by an input "N"(variable source) */
    int variable = -1;  /* Memory: a Cell, or -1 for memory[(i + offset) & 7] */
    int source = -1;    /* tied: the input's variable */
    int offset = 0;
    int fixed = -1;     /* an index into fixed_registers() */
    uint64_t value = 0; /* Immediate */
};

enum class Action {
    Move,     /* d = a, zero extended from `bits` */
    Add,      /* d += a */
    Xor,      /* d ^= a (32 or 64 bits) */
    Sum,      /* d = a + b */
    Literal,  /* d = value */
    AddValue, /* d += value */
    Load,     /* d = the memory operand a */
    LoadAdd,  /* d += the memory operand a (x86-64) */
    Store,    /* the memory operand d = a */
    StoreAdd  /* the memory operand d += a (x86-64) */
};

struct Step {
    Action action = Action::Move;
    int d = -1, a = -1, b = -1;
    int bits = 64;
    uint64_t value = 0;
};

enum class StatementKind {
    Asm,
    Arithmetic,
    Divide,
    Atomic,
    Call,
    CellCall,
    Mix,
    If,
    Loop
};

struct Statement {
    StatementKind kind = StatementKind::Asm;
    /* the variables of a statement that is not an asm, and its constants */
    int d = -1, a = -1, b = -1, c = -1;
    uint64_t k1 = 0, k2 = 0;
    int offset = 0;
    common::vector<Statement>
        body; /* If, Loop; Asm: what follows it (calls, then the temporaries' uses) */
    /* Asm */
    common::vector<Operand> operands; /* the outputs first */
    common::vector<Step> steps;
    std::array<int, 2> clobbers = {-1, -1};
    bool clobbers_memory = false, is_volatile = false;
    bool jumps =
        false;     /* to be an asm goto, if an output can decide the jump */
    int jump = -1; /* asm goto: jumps when this output is odd ... */
    int jump_variable = -1; /* ... over `variable ^= k1` */
    int label = 0;
};

struct Function {
    common::vector<Variable> variables;
    common::vector<Statement> body;
    int live =
        0; /* the variables [0, live) are initialized and hashed at the end */
    int index = 0; /* the loop counter's variable */
    int label_count = 0;
};

struct FixedRegister {
    const char *name;
    const char *letter; /* null: through a register variable */
};

constexpr std::array<FixedRegister, 11> x64_registers = {{
    {.name = "rax", .letter = "a"},
    {.name = "rbx", .letter = "b"},
    {.name = "rcx", .letter = "c"},
    {.name = "rdx", .letter = "d"},
    {.name = "rsi", .letter = "S"},
    {.name = "rdi", .letter = "D"},
    {.name = "r8", .letter = nullptr},
    {.name = "r9", .letter = nullptr},
    {.name = "r10", .letter = nullptr},
    {.name = "r11", .letter = nullptr},
    {.name = "r12", .letter = nullptr},
}};
/* (the last three are never clobbered: the frame's, the link and the platform's register,
   which Apple reserves) */
constexpr std::array<FixedRegister, 15> arm64_registers = {{
    {.name = "x0", .letter = nullptr},
    {.name = "x1", .letter = nullptr},
    {.name = "x2", .letter = nullptr},
    {.name = "x3", .letter = nullptr},
    {.name = "x7", .letter = nullptr},
    {.name = "x8", .letter = nullptr},
    {.name = "x9", .letter = nullptr},
    {.name = "x12", .letter = nullptr},
    {.name = "x16", .letter = nullptr},
    {.name = "x17", .letter = nullptr},
    {.name = "x19", .letter = nullptr},
    {.name = "x20", .letter = nullptr},
    {.name = "x29", .letter = nullptr},
    {.name = "x30", .letter = nullptr},
    {.name = "x18", .letter = nullptr},
}};

uint64_t truncated(uint64_t value, int bits)
{
    if (bits == 64)
        return value;
    return value & ((1ULL << bits) - 1);
}

/* ---- generation ---- */

struct Generator {
    Random random;
    AsmTarget target = AsmTarget::X64;
#ifdef __APPLE__
    int reserved = 1; /* x18 */
#else
    int reserved = 0;
#endif
    Function *function = nullptr;

    bool x64() const
    {
        return target == AsmTarget::X64;
    }
    const FixedRegister &fixed_register(int index) const
    {
        if (x64())
            return x64_registers[static_cast<size_t>(index)];
        return arm64_registers[static_cast<size_t>(index)];
    }
    int fixed_register_count() const
    {
        if (x64())
            return static_cast<int>(x64_registers.size());
        return static_cast<int>(arm64_registers.size()) - reserved;
    }
    const Variable &variable(int index) const
    {
        return function->variables[index];
    }

    /* a variable that has a value: one of the live ones, or the counter */
    int readable()
    {
        if (random.chance(5))
            return function->index;
        return random.below(function->live);
    }
    /* a live variable held in a general register, not a cell */
    int integer(bool index_too)
    {
        for (int tries = 0; tries < 40; tries++) {
            const int v = readable();
            const VariableKind kind = variable(v).kind;
            if (kind == VariableKind::Integer ||
                (kind == VariableKind::Index && index_too))
                return v;
        }
        return 0; /* (variable 0 is one always) */
    }
    /* an initialized double, or -1 */
    int vector()
    {
        for (int tries = 0; tries < 20; tries++) {
            const int v = random.below(function->live);
            if (variable(v).kind == VariableKind::Vector)
                return v;
        }
        return -1;
    }
    int cell()
    {
        for (int v = 0; v < function->live; v++)
            if (variable(v).kind == VariableKind::Cell && random.chance(60))
                return v;
        return -1;
    }
    int random_bits()
    {
        constexpr std::array<int, 8> widths = {64, 64, 64, 64, 32, 32, 16, 8};
        return widths[static_cast<size_t>(
            random.below(static_cast<int>(widths.size())))];
    }

    Statement arithmetic(int d);
    Statement call();
    Statement statement(int depth);
    void statements(common::vector<Statement> *list, int count, int depth);
    Statement asm_statement();
    void asm_operands(Statement *s);
    bool asm_steps(Statement *s);
    void asm_uses(Statement *s);
    bool fix(const Statement &s, Operand *o);
    void generate(Function *f);
};

Statement Generator::arithmetic(int d)
{
    Statement s;
    s.kind = StatementKind::Arithmetic;
    s.d = d;
    s.a = readable();
    s.b = readable();
    s.k1 = random.next() >> random.below(60) | 1;
    s.k2 = random.next() >> random.below(60);
    return s;
}

Statement Generator::call()
{
    Statement s;
    s.kind = StatementKind::Call;
    s.d = random.below(function->live);
    s.a = readable();
    s.offset = random.below(memory_words);
    /* (a division, an atomic: what takes the scratch and fixed registers without a call) */
    if (random.chance(25)) {
        s.kind = StatementKind::Divide;
        s.b = readable();
        s.k1 = random.next();
        return s;
    }
    if (random.chance(20)) {
        s.kind = StatementKind::Atomic;
        s.k1 = static_cast<uint64_t>(random.below(4));
        return s;
    }
    if (random.chance(40)) {
        s.kind = StatementKind::Mix;
        s.b = readable();
        s.c = readable();
        return s;
    }
    const int c = cell();
    if (c >= 0 && random.chance(60)) {
        s.kind = StatementKind::CellCall;
        s.b = c;
    }
    return s;
}

/* give O a fixed register, unless the statement's other operands rule them all out */
bool Generator::fix(const Statement &s, Operand *o)
{
    const int candidate = random.below(fixed_register_count());
    for (int k = 0; k < std::ssize(s.operands); k++) {
        const Operand &other = s.operands[k];
        if (other.fixed != candidate)
            continue;
        /* one register may serve an input and a later-written output (as cpuid's eax) */
        const bool shared =
            other.output && !o->output && !other.early && !other.reads;
        if (!shared)
            return false;
    }
    o->fixed = candidate;
    return true;
}

void Generator::asm_operands(Statement *s)
{
    /* registers one statement may ask for.  clang and gcc take 13 or more on x86-64; vcc gives
       operands 11 (codegen/vir/lower-asm.cpp, asm_register_take), an operand in memory one for its
       address, and a register output of asm goto two */
    int room = 11;
    if (!x64())
        room = 20;
    int output_cost = 1;
    if (s->jumps)
        output_cost = 2;
    int outputs = random.between(1, 4);
    if (random.chance(45))
        outputs = random.between(4, 10);
    const int early_percent = random.between(0, 4) * 25;
    const bool fixed_registers = random.chance(25);
    /* (vcc refuses x86-64's vector outputs of asm goto) */
    const bool vectors = random.chance(25) && !(s->jumps && x64());
    std::array<bool, 256> taken = {};
    bool memory_taken = false;

    for (int k = 0; k < outputs && room >= output_cost; k++) {
        Operand o;
        o.output = true;
        o.early = random.chance(early_percent);
        if (random.chance(12)) {
            o.kind = OperandKind::Memory;
            o.early = false;
            o.reads = random.chance(50);
            o.variable = cell();
            o.offset = random.below(memory_words);
            if (o.variable >= 0) {
                if (taken[static_cast<size_t>(o.variable)])
                    continue;
                taken[static_cast<size_t>(o.variable)] = true;
            } else {
                /* (the offsets of one statement's memory operands differ) */
                if (memory_taken)
                    continue;
                memory_taken = true;
            }
            room--;
            s->operands.push_back(o);
            continue;
        }
        bool vector_output = vectors && random.chance(40);
        int v = random.below(function->live);
        const VariableKind kind = variable(v).kind;
        const bool live_output = random.chance(50) &&
                                 !taken[static_cast<size_t>(v)] &&
                                 (kind == VariableKind::Integer ||
                                  (kind == VariableKind::Vector && vectors));
        if (live_output) {
            vector_output = kind == VariableKind::Vector;
            o.reads = random.chance(50);
        } else {
            v = static_cast<int>(function->variables.size());
            Variable &t = function->variables.emplace_back();
            t.kind = VariableKind::Temporary;
            t.vector = vector_output;
            t.bits = 64;
            if (!vector_output)
                t.bits = random_bits();
        }
        if (vector_output)
            o.kind = OperandKind::Vector;
        o.variable = v;
        taken[static_cast<size_t>(v)] = true;
        /* tied: the value comes from any integer variable, converted */
        if (!o.reads && !vector_output && random.chance(20)) {
            o.reads = true;
            o.tied = true;
            o.source = integer(true);
        }
        if (!vector_output || s->jumps) {
            room -= output_cost;
        }
        if (!vector_output) {
            if (fixed_registers && !o.tied && random.chance(50))
                fix(*s, &o);
        }
        s->operands.push_back(o);
    }

    const int inputs = random.between(0, 5);
    for (int k = 0; k < inputs && room > 0; k++) {
        Operand o;
        const int pick = random.below(100);
        if (pick < 12) {
            o.kind = OperandKind::Immediate;
            o.value = static_cast<uint64_t>(random.below(4096));
            s->operands.push_back(o);
            continue;
        }
        if (pick < 26) {
            o.kind = OperandKind::Memory;
            o.variable = cell();
            o.offset = random.below(memory_words);
            if (o.variable >= 0 && taken[static_cast<size_t>(o.variable)])
                continue;
            if (o.variable < 0) {
                if (memory_taken)
                    continue;
                memory_taken = true;
            }
            room--;
            s->operands.push_back(o);
            continue;
        }
        if (vectors && pick < 50) {
            o.kind = OperandKind::Vector;
            o.variable = vector();
            if (o.variable >= 0)
                s->operands.push_back(o);
            continue;
        }
        o.variable = integer(true);
        /* the same variable as an output's, on purpose: the value before the asm */
        for (int j = 0; j < std::ssize(s->operands) && random.chance(30); j++) {
            const Operand &other = s->operands[j];
            if (other.output && other.kind == OperandKind::Register &&
                variable(other.variable).kind == VariableKind::Integer)
                o.variable = other.variable;
        }
        if (x64() && variable(o.variable).bits == 64 && random.chance(20))
            o.kind = OperandKind::RegisterOrMemory;
        else if (fixed_registers && random.chance(40))
            fix(*s, &o);
        room--;
        s->operands.push_back(o);
    }
    /* a clobbered register, really overwritten */
    for (int &clobber : s->clobbers) {
        if (room < 1 || !random.chance(20))
            continue;
        int clobberable = fixed_register_count();
        if (!x64())
            clobberable = static_cast<int>(arm64_registers.size()) - 3;
        const int candidate = random.below(clobberable);
        bool used = s->clobbers[0] == candidate;
        for (int k = 0; k < std::ssize(s->operands); k++)
            used = used || s->operands[k].fixed == candidate;
        if (used)
            continue;
        clobber = candidate;
        room--;
    }
}

/* the body under construction: what each operand holds at this point */
struct Body {
    Generator *g = nullptr;
    Statement *s = nullptr;
    std::array<bool, 32> full = {}; /* the register's 64 bits are the body's */
    std::array<bool, 32> read = {}; /* an input that some step read */
    bool inputs_gone =
        false; /* an output that may share an input's register was written */

    Operand &at(int k)
    {
        return s->operands[k];
    }
    Step &step(Action action, int d, int a)
    {
        Step &n = s->steps.emplace_back();
        n.action = action;
        n.d = d;
        n.a = a;
        n.bits = bits(a);
        return n;
    }
    /* the meaningful bits of operand k now */
    int bits(int k)
    {
        if (k < 0 || full[static_cast<size_t>(k)])
            return 64;
        const Operand &o = at(k);
        if (o.kind != OperandKind::Register)
            return 64;
        return g->variable(o.variable).bits;
    }
    bool is_readable(int k)
    {
        const Operand &o = at(k);
        if (o.kind == OperandKind::Immediate)
            return true;
        if (o.kind == OperandKind::Memory)
            return !inputs_gone && (!o.output || o.reads);
        if (o.output)
            return o.reads || full[static_cast<size_t>(k)];
        return !inputs_gone;
    }
    bool is_general(int k)
    {
        return at(k).kind == OperandKind::Register;
    }
    void wrote(int d)
    {
        full[static_cast<size_t>(d)] = true;
        if (!at(d).early)
            inputs_gone = true;
    }
    void mark(int a)
    {
        if (a >= 0)
            read[static_cast<size_t>(a)] = true;
    }
    /* d, a register, from a; false when no one instruction does it */
    bool move(int d, int a)
    {
        const Operand &to = at(d), &from = at(a);
        if (to.kind == OperandKind::Vector) {
            if (from.kind != OperandKind::Vector &&
                (from.kind != OperandKind::Register || bits(a) != 64))
                return false;
        }
        Action action = Action::Move;
        if (from.kind == OperandKind::Memory)
            action = Action::Load;
        step(action, d, a);
        mark(a);
        wrote(d);
        return true;
    }
    /* d += a or d ^= a, d holding 64 bits */
    bool fold(int d, int a)
    {
        const Operand &to = at(d), &from = at(a);
        if (to.kind == OperandKind::Vector) {
            if (from.kind != OperandKind::Vector)
                return false;
        } else if (from.kind == OperandKind::Vector) {
            return false;
        }
        Action action = Action::Add;
        if (from.kind == OperandKind::Memory) {
            if (!g->x64())
                return false;
            action = Action::LoadAdd;
        } else if (from.kind == OperandKind::Register &&
                   to.kind == OperandKind::Register && bits(a) >= 32 &&
                   g->random.chance(50)) {
            action = Action::Xor;
        }
        step(action, d, a);
        mark(a);
        wrote(d);
        return true;
    }
    /* an operand other than d that can be read now, or -1 */
    int source(int d)
    {
        for (int tries = 0; tries < 30; tries++) {
            const int k = g->random.below(static_cast<int>(s->operands.size()));
            if (k != d && is_readable(k))
                return k;
        }
        return -1;
    }
    /* the one instruction that first writes the output d */
    void first_write(int d)
    {
        Operand &o = at(d);
        if (o.reads) {
            const int a = source(d);
            if (bits(d) < 64) /* (its upper bits are garbage: extended) */
                step(Action::Move, d, d);
            else if (a >= 0 && fold(d, a))
                return;
            else if (o.kind == OperandKind::Vector)
                step(Action::Add, d, d);
            else
                step(Action::AddValue, d, -1).value = 1 + g->random.next() % 99;
            wrote(d);
            return;
        }
        for (int tries = 0; tries < 12; tries++) {
            const int a = source(d), b = source(d);
            if (a < 0)
                break;
            if (b >= 0 && is_general(d) && is_general(a) && is_general(b) &&
                bits(a) == 64 && bits(b) == 64) {
                step(Action::Sum, d, a).b = b;
                mark(a);
                mark(b);
                wrote(d);
                return;
            }
            if (move(d, a))
                return;
        }
        Step &n = step(Action::Literal, d, -1);
        if (o.kind == OperandKind::Register)
            n.value = static_cast<uint64_t>(1 + g->random.below(4095));
        wrote(d);
    }
};

/* false: an input that no step reads (a vector, with general outputs only) */
bool Generator::asm_steps(Statement *s)
{
    Body body = {.g = this, .s = s};
    common::vector<int> early, late, stores, inputs;

    for (int k = 0; k < std::ssize(s->operands); k++) {
        const Operand &o = s->operands[k];
        if (!o.output)
            inputs.push_back(k);
        else if (o.kind == OperandKind::Memory)
            stores.push_back(k);
        else if (o.early)
            early.push_back(k);
        else
            late.push_back(k);
    }
    for (common::vector<int> *list : {&early, &late, &inputs})
        for (int k = static_cast<int>(list->size()) - 1; k > 0; k--)
            std::swap((*list)[k], (*list)[random.below(k + 1)]);
    for (int k = 0; k < std::ssize(early); k++)
        body.first_write(early[k]);
    /* the sweep: every input (and the old value of a + output) is read after those writes */
    for (int k = 0; k < std::ssize(inputs) && static_cast<int>(early.size());
         k++)
        for (int tries = 0; tries < 4; tries++) {
            const int d = early[random.below(static_cast<int>(early.size()))];
            if (body.fold(d, inputs[k]))
                break;
            if (s->operands[inputs[k]].kind == OperandKind::Memory) {
                /* (arm64 has no add from memory: what the load replaces moves on first) */
                const int other =
                    early[random.below(static_cast<int>(early.size()))];
                if (other != d && body.is_general(d) &&
                    body.is_general(other) && body.fold(other, d)) {
                    body.move(d, inputs[k]);
                    break;
                }
            }
        }
    for (int k = 0; k < std::ssize(stores); k++) {
        const int m = stores[k];
        /* an output that is also read: loaded before it is overwritten */
        if (s->operands[m].reads && !early.empty())
            body.fold(early[random.below(static_cast<int>(early.size()))], m);
        int from = -1;
        for (int tries = 0; tries < 30 && from < 0; tries++) {
            const int a = random.below(static_cast<int>(s->operands.size()));
            if (body.is_general(a) && body.is_readable(a) && body.bits(a) == 64)
                from = a;
        }
        Action action = Action::Store;
        if (from >= 0 && s->operands[m].reads && x64() && random.chance(70))
            action = Action::StoreAdd;
        body.step(action, m, from); /* (from < 0: stores zero) */
        body.mark(from);
    }
    for (int k = 0; k < std::ssize(late); k++)
        body.first_write(late[k]);
    /* every register written so far is the body's own: mix them */
    for (int k = random.below(4); k > 0; k--) {
        if (static_cast<int>(early.size()) + std::ssize(late) < 2)
            break;
        int at = random.below(static_cast<int>(early.size()) +
                              static_cast<int>(late.size()));
        int d = -1;
        if (at < std::ssize(early))
            d = early[at];
        else
            d = late[at - static_cast<int>(early.size())];
        const int a = body.source(d);
        if (a >= 0)
            body.fold(d, a);
    }
    for (int k = 0;
         k < std::ssize(late) + static_cast<int>(early.size()) && s->jumps;
         k++) {
        int d = -1;
        if (k < std::ssize(late))
            d = late[k];
        else
            d = early[k - static_cast<int>(late.size())];
        if (!body.is_general(d))
            continue;
        s->jump = d;
        s->jump_variable = integer(false);
        s->k1 = random.next();
        s->label = function->label_count++;
        break;
    }
    for (int k = 0; k < std::ssize(inputs); k++)
        if (!body.read[static_cast<size_t>(inputs[k])])
            return false;
    return true;
}

/* what reads the asm's temporaries: at once, or after a call */
void Generator::asm_uses(Statement *s)
{
    if (random.chance(40))
        s->body.push_back(call());
    for (int k = 0; k < std::ssize(s->operands); k++) {
        const Operand &o = s->operands[k];
        if (!o.output || o.variable < 0 ||
            variable(o.variable).kind != VariableKind::Temporary)
            continue;
        if (random.chance(12))
            continue; /* an output nothing reads */
        Statement use = arithmetic(random.below(function->live));
        use.a = o.variable;
        use.b = use.d;
        s->body.push_back(use);
        if (random.chance(10))
            s->body.push_back(call());
    }
}

Statement Generator::asm_statement()
{
    Statement s;
    while (true) {
        const int labels = function->label_count;
        const int variables = static_cast<int>(function->variables.size());
        s = {};
        s.jumps = random.chance(20);
        asm_operands(&s);
        if (!s.operands.empty() && s.operands[0].output && asm_steps(&s))
            break;
        function->label_count = labels;
        function->variables.resize(static_cast<size_t>(variables));
    }
    s.is_volatile = random.chance(50);
    s.clobbers_memory = random.chance(20);
    asm_uses(&s);
    return s;
}

Statement Generator::statement(int depth)
{
    const int pick = random.below(100);
    if (pick < 45)
        return asm_statement();
    if (pick < 60)
        return arithmetic(random.below(function->live));
    if (pick < 80 || depth > 1)
        return call();
    Statement s;
    s.kind = StatementKind::If;
    s.a = readable();
    s.k1 = 1ULL << random.below(variable(s.a).bits);
    if (pick >= 92) {
        s.kind = StatementKind::Loop;
        s.k1 = static_cast<uint64_t>(random.between(1, 3));
    }
    statements(&s.body, random.between(1, 2), depth + 1);
    return s;
}

void Generator::statements(common::vector<Statement> *list, int count,
                           int depth)
{
    for (int k = 0; k < count; k++) {
        const Statement s = statement(depth);
        list->push_back(s);
    }
}

void Generator::generate(Function *f)
{
    function = f;
    int live = random.between(2, 6);
    if (random.chance(50))
        live = random.between(6, 14);
    const bool vectors = random.chance(30);
    for (int k = 0; k < live; k++) {
        Variable &v = f->variables.emplace_back();
        v.bits = random_bits();
        if (k > 0 && vectors && random.chance(35)) {
            v.kind = VariableKind::Vector;
            v.vector = true;
            v.bits = 64;
        } else if (k > 0 && random.chance(12)) {
            v.kind = VariableKind::Cell;
            v.bits = 64;
            v.aligned = random.chance(40);
        }
    }
    f->live = live;
    f->index = static_cast<int>(f->variables.size());
    f->variables.emplace_back().kind = VariableKind::Index;
    f->body.push_back(asm_statement());
    statements(&f->body, random.between(0, 3), 0);
}

/* ---- the answers ---- */

struct Machine {
    AsmTarget target = AsmTarget::X64;
    const Function *function = nullptr;
    std::array<uint64_t, 2048> value = {};
    std::array<uint64_t, memory_words> memory = {};

    void assign(int v, uint64_t x)
    {
        value[static_cast<size_t>(v)] =
            truncated(x, function->variables[v].bits);
    }
    uint64_t of(int v) const
    {
        return value[static_cast<size_t>(v)];
    }
    uint64_t *cell(const Operand &o)
    {
        if (o.variable >= 0)
            return &value[static_cast<size_t>(o.variable)];
        return &memory[static_cast<size_t>(
            (of(function->index) + static_cast<uint64_t>(o.offset)) %
            memory_words)];
    }
    void run_asm(const Statement &s);
    void run(const common::vector<Statement> &list);
};

uint64_t change(uint64_t *p, uint64_t x)
{
    const uint64_t previous = *p;
    *p = (previous ^ x) + 7;
    return previous;
}

uint64_t mix(uint64_t a, uint64_t b, uint64_t c)
{
    return (a ^ b * 3) + (c >> 3);
}

void Machine::run_asm(const Statement &s)
{
    std::array<uint64_t, 32> reg = {};
    for (int k = 0; k < std::ssize(s.operands); k++) {
        const Operand &o = s.operands[k];
        uint64_t &r = reg[static_cast<size_t>(k)];
        if (o.kind == OperandKind::Immediate)
            r = o.value;
        else if (o.kind == OperandKind::Memory)
            continue;
        else if (o.tied)
            r = truncated(of(o.source), function->variables[o.variable].bits);
        else if (!o.output || o.reads)
            r = of(o.variable);
    }
    for (int k = 0; k < std::ssize(s.steps); k++) {
        const Step &t = s.steps[k];
        uint64_t a = 0, b = 0;
        if (t.a >= 0)
            a = truncated(reg[static_cast<size_t>(t.a)], t.bits);
        if (t.b >= 0)
            b = reg[static_cast<size_t>(t.b)];
        uint64_t &d = reg[static_cast<size_t>(t.d)];
        switch (t.action) {
        case Action::Move:
            d = a;
            break;
        case Action::Add:
            /* x86-64 adds in the source's width: 32 bits clear the upper half, fewer keep it */
            if (target == AsmTarget::X64 && t.bits < 64) {
                const uint64_t low = truncated(d + a, t.bits);
                d -= truncated(d, t.bits);
                if (t.bits == 32)
                    d = 0;
                d += low;
                break;
            }
            d += a;
            break;
        case Action::Xor:
            d = truncated(d, t.bits) ^ a;
            break;
        case Action::Sum:
            d = a + b;
            break;
        case Action::Literal:
            d = t.value;
            break;
        case Action::AddValue:
            d += t.value;
            break;
        case Action::Load:
            d = *cell(s.operands[t.a]);
            break;
        case Action::LoadAdd:
            d += *cell(s.operands[t.a]);
            break;
        case Action::Store:
            *cell(s.operands[t.d]) = a;
            break;
        case Action::StoreAdd:
            *cell(s.operands[t.d]) += a;
            break;
        }
    }
    for (int k = 0; k < std::ssize(s.operands); k++) {
        const Operand &o = s.operands[k];
        if (o.output && o.kind != OperandKind::Memory)
            assign(o.variable, reg[static_cast<size_t>(k)]);
    }
    if (s.jump >= 0 && !(reg[static_cast<size_t>(s.jump)] & 1))
        assign(s.jump_variable, of(s.jump_variable) ^ s.k1);
}

void Machine::run(const common::vector<Statement> &list)
{
    for (int k = 0; k < std::ssize(list); k++) {
        const Statement &s = list[k];
        switch (s.kind) {
        case StatementKind::Asm:
            run_asm(s);
            run(s.body);
            break;
        case StatementKind::Arithmetic:
            assign(s.d, of(s.a) * s.k1 + (of(s.b) ^ s.k2));
            break;
        case StatementKind::Divide:
            assign(s.d, of(s.a) / (of(s.b) | 1) + of(s.a) % 1000003 + s.k1);
            break;
        case StatementKind::Atomic: {
            uint64_t &word = memory[static_cast<size_t>(s.offset)];
            const uint64_t before = word, x = of(s.a);
            switch (s.k1) {
            case 0:
                word += x;
                break;
            case 1:
                word ^= x;
                break;
            case 2:
                word &= x;
                break;
            default:
                word = x;
                break;
            }
            assign(s.d, before);
            break;
        }
        case StatementKind::Call: {
            const uint64_t r =
                change(&memory[static_cast<size_t>(s.offset)], of(s.a));
            assign(s.d, of(s.d) + r);
            break;
        }
        case StatementKind::CellCall: {
            const uint64_t before = of(s.d);
            const uint64_t r =
                change(&value[static_cast<size_t>(s.b)], of(s.a));
            assign(s.d, before ^ r);
            break;
        }
        case StatementKind::Mix:
            assign(s.d, mix(of(s.a), of(s.b), of(s.c)));
            break;
        case StatementKind::If:
            if (of(s.a) & s.k1)
                run(s.body);
            break;
        case StatementKind::Loop:
            for (uint64_t n = 0; n < s.k1; n++)
                run(s.body);
            break;
        }
    }
}

uint64_t initial_value(uint64_t x, int k)
{
    const auto n = static_cast<uint64_t>(k);
    return x * (2 * n + 3) + (x >> (n + 1));
}

uint64_t answer(AsmTarget target, const Function &f, uint64_t x,
                uint64_t iterations)
{
    Machine m;
    m.target = target;
    m.function = &f;
    if (f.variables.size() > m.value.size())
        abort();
    for (int k = 0; k < memory_words; k++)
        m.memory[static_cast<size_t>(k)] = x + static_cast<uint64_t>(k) * 11;
    for (int k = 0; k < f.live; k++)
        m.assign(k, initial_value(x, k));
    for (uint64_t i = 0; i < iterations; i++) {
        m.assign(f.index, i);
        m.run(f.body);
    }
    uint64_t hash = 0;
    for (int k = 0; k < f.live; k++)
        hash = hash * 31 + m.of(k);
    for (const uint64_t word : m.memory)
        hash = hash * 31 + word;
    return hash;
}

/* ---- the C text ---- */

struct Writer {
    AsmTarget target = AsmTarget::X64;
    const Generator *generator = nullptr;
    const Function *function = nullptr;
    common::Buffer *out = nullptr;

    char *name(int v) const
    {
        const Variable &variable = function->variables[v];
        switch (variable.kind) {
        case VariableKind::Index:
            return text_dup("i");
        case VariableKind::Cell:
            return text_format("c%d", v);
        case VariableKind::Temporary:
            return text_format("t%d", v);
        default:
            return text_format("v%d", v);
        }
    }
    const char *type(int v) const
    {
        const Variable &variable = function->variables[v];
        if (variable.vector)
            return "double";
        switch (variable.bits) {
        case 8:
            return "u8";
        case 16:
            return "u16";
        case 32:
            return "u32";
        default:
            return "u64";
        }
    }
    /* v's value as a u64 */
    char *value(int v) const
    {
        if (function->variables[v].vector)
            return text_format("bits(%s)", name(v));
        if (function->variables[v].bits == 64)
            return name(v);
        return text_format("(u64)%s", name(v));
    }
    void indent(int depth) const
    {
        common::buffer_format_append(out, "%*s", 4 * depth, "");
    }
    /* v = the u64 EXPRESSION */
    void assign(int depth, int v, const char *expression) const
    {
        indent(depth);
        if (function->variables[v].vector)
            common::buffer_format_append(out, "%s = from_bits(%s);\n", name(v),
                                         expression);
        else
            common::buffer_format_append(out, "%s = (%s)(%s);\n", name(v),
                                         type(v), expression);
    }
    char *reference(int k, int bits) const;
    char *vector_reference(int k) const
    {
        if (target == AsmTarget::X64)
            return text_format("%%[o%d]", k);
        return text_format("%%d[o%d]", k);
    }
    void step(const Statement &s, const Step &t) const;
    void step_arm64(const Statement &s, const Step &t) const;
    char *register_variable(int k) const
    {
        return text_format("r%d", k);
    }
    bool bound(const Operand &o) const
    {
        return o.fixed >= 0 && !generator->fixed_register(o.fixed).letter;
    }
    void operand(const Statement &s, int k) const;
    void asm_statement(int depth, const Statement &s) const;
    void statements(int depth, const common::vector<Statement> &list) const;
    void definition(int number) const;
};

/* operand k's general register, BITS of it */
char *Writer::reference(int k, int bits) const
{
    const char *modifier = "x";
    if (target == AsmTarget::X64) {
        modifier = "q";
        if (bits == 32)
            modifier = "k";
        else if (bits == 16)
            modifier = "w";
        else if (bits == 8)
            modifier = "b";
    } else if (bits < 64) {
        modifier = "w";
    }
    return text_format("%%%s[o%d]", modifier, k);
}

const char *x64_suffix(int bits)
{
    switch (bits) {
    case 8:
        return "b";
    case 16:
        return "w";
    case 32:
        return "l";
    default:
        return "q";
    }
}

void Writer::step(const Statement &s, const Step &t) const
{
    if (target == AsmTarget::Arm64) {
        step_arm64(s, t);
        return;
    }
    OperandKind from = OperandKind::Immediate;
    if (t.a >= 0)
        from = s.operands[t.a].kind;
    const bool to_vector = s.operands[t.d].kind == OperandKind::Vector;
    const char *d = reference(t.d, 64);
    if (to_vector)
        d = vector_reference(t.d);
    const char *a = "$0";
    if (from == OperandKind::Register)
        a = reference(t.a, t.bits);
    else if (t.a >= 0)
        a = text_format("%%[o%d]", t.a);
    const char *suffix = x64_suffix(t.bits);
    switch (t.action) {
    case Action::Move:
        if (to_vector && from == OperandKind::Vector)
            common::buffer_format_append(out, "movaps %s, %s", a, d);
        else if (!to_vector && from == OperandKind::Register && t.bits == 32)
            common::buffer_format_append(out, "movl %s, %s", a,
                                         reference(t.d, 32));
        else if (!to_vector && from == OperandKind::Register && t.bits < 32)
            common::buffer_format_append(out, "movz%sl %s, %s", suffix, a,
                                         reference(t.d, 32));
        else
            common::buffer_format_append(out, "movq %s, %s", a, d);
        break;
    case Action::Add:
        if (to_vector)
            common::buffer_format_append(out, "paddq %s, %s", a, d);
        else
            common::buffer_format_append(out, "add%s %s, %s", suffix, a,
                                         reference(t.d, t.bits));
        break;
    case Action::Xor:
        common::buffer_format_append(out, "xor%s %s, %s", suffix, a,
                                     reference(t.d, t.bits));
        break;
    case Action::Sum:
        common::buffer_format_append(out, "leaq (%s,%s), %s", a,
                                     reference(t.b, 64), d);
        break;
    case Action::Literal:
        if (to_vector)
            common::buffer_format_append(out, "pxor %s, %s", d, d);
        else
            common::buffer_format_append(
                out, "movq $%llu, %s", static_cast<unsigned long long>(t.value),
                d);
        break;
    case Action::AddValue:
        common::buffer_format_append(
            out, "addq $%llu, %s", static_cast<unsigned long long>(t.value), d);
        break;
    case Action::Load:
        common::buffer_format_append(out, "movq %s, %s", a, d);
        break;
    case Action::LoadAdd:
        common::buffer_format_append(out, "addq %s, %s", a, d);
        break;
    case Action::Store:
        common::buffer_format_append(out, "movq %s, %%[o%d]", a, t.d);
        break;
    case Action::StoreAdd:
        common::buffer_format_append(out, "addq %s, %%[o%d]", a, t.d);
        break;
    }
}

void Writer::step_arm64(const Statement &s, const Step &t) const
{
    OperandKind from = OperandKind::Immediate;
    if (t.a >= 0)
        from = s.operands[t.a].kind;
    const bool to_vector = s.operands[t.d].kind == OperandKind::Vector;
    const char *d = reference(t.d, 64);
    if (to_vector)
        d = vector_reference(t.d);
    const char *a = "xzr";
    if (from == OperandKind::Register)
        a = reference(t.a, t.bits);
    else if (from == OperandKind::Vector)
        a = vector_reference(t.a);
    else if (t.a >= 0)
        a = text_format("%%[o%d]", t.a);
    const char *extend = "uxtw";
    if (t.bits == 16)
        extend = "uxth";
    else if (t.bits == 8)
        extend = "uxtb";
    switch (t.action) {
    case Action::Move:
        if (to_vector || from == OperandKind::Vector)
            common::buffer_format_append(out, "fmov %s, %s", d, a);
        else if (t.bits < 32)
            common::buffer_format_append(out, "%s %s, %s", extend,
                                         reference(t.d, 32), a);
        else
            common::buffer_format_append(out, "mov %s, %s",
                                         reference(t.d, t.bits), a);
        break;
    case Action::Add:
        if (t.bits < 64)
            common::buffer_format_append(out, "add %s, %s, %s, %s", d, d, a,
                                         extend);
        else
            common::buffer_format_append(out, "add %s, %s, %s", d, d, a);
        break;
    case Action::Xor:
        common::buffer_format_append(out, "eor %s, %s, %s",
                                     reference(t.d, t.bits),
                                     reference(t.d, t.bits), a);
        break;
    case Action::Sum:
        common::buffer_format_append(out, "add %s, %s, %s", d, a,
                                     reference(t.b, 64));
        break;
    case Action::Literal:
        if (to_vector)
            common::buffer_format_append(out, "movi %s, #0", d);
        else
            common::buffer_format_append(
                out, "mov %s, #%llu", d,
                static_cast<unsigned long long>(t.value));
        break;
    case Action::AddValue:
        common::buffer_format_append(out, "add %s, %s, #%llu", d, d,
                                     static_cast<unsigned long long>(t.value));
        break;
    case Action::Load:
        common::buffer_format_append(out, "ldr %s, %s", d, a);
        break;
    case Action::Store:
        common::buffer_format_append(out, "str %s, %%[o%d]", a, t.d);
        break;
    case Action::LoadAdd:
    case Action::StoreAdd:
        abort(); /* (never generated for arm64) */
    }
}

void Writer::operand(const Statement &s, int k) const
{
    const Operand &o = s.operands[k];
    const char *prefix = "";
    if (o.output) {
        prefix = "=";
        if (o.reads && !o.tied)
            prefix = "+";
    }
    const char *early = "";
    if (o.early)
        early = "&";
    const char *letter = "r";
    switch (o.kind) {
    case OperandKind::Register:
        if (o.fixed >= 0 && !bound(o))
            letter = generator->fixed_register(o.fixed).letter;
        break;
    case OperandKind::Vector:
        letter = "x";
        if (target == AsmTarget::Arm64)
            letter = "w";
        break;
    case OperandKind::Memory:
        letter = "m";
        break;
    case OperandKind::RegisterOrMemory:
        letter = "rm";
        break;
    case OperandKind::Immediate:
        common::buffer_format_append(out, "[o%d] \"i\"(%llu)", k,
                                     static_cast<unsigned long long>(o.value));
        return;
    }
    common::buffer_format_append(out, "[o%d] \"%s%s%s\"(", k, prefix, early,
                                 letter);
    if (o.kind == OperandKind::Memory && o.variable < 0)
        common::buffer_format_append(out, "memory[(i + %d) & 7])", o.offset);
    else if (bound(o))
        common::buffer_format_append(out, "%s)", register_variable(k));
    else
        common::buffer_format_append(out, "%s)", name(o.variable));
}

void Writer::asm_statement(int depth, const Statement &s) const
{
    indent(depth);
    common::buffer_format_append(out, "{\n");
    depth++;
    for (int k = 0; k < std::ssize(s.operands); k++) {
        const Operand &o = s.operands[k];
        if (o.output && o.variable >= 0 &&
            function->variables[o.variable].kind == VariableKind::Temporary) {
            indent(depth);
            common::buffer_format_append(out, "%s %s;\n", type(o.variable),
                                         name(o.variable));
        }
    }
    for (int k = 0; k < std::ssize(s.operands); k++) {
        const Operand &o = s.operands[k];
        if (!bound(o))
            continue;
        indent(depth);
        common::buffer_format_append(out, "register %s %s __asm__(\"%s\")",
                                     type(o.variable), register_variable(k),
                                     generator->fixed_register(o.fixed).name);
        if (!o.output || o.reads)
            common::buffer_format_append(out, " = %s", name(o.variable));
        common::buffer_format_append(out, ";\n");
    }
    indent(depth);
    const char *kind = "";
    if (s.jump >= 0)
        kind = " goto";
    else if (s.is_volatile)
        kind = " __volatile__";
    common::buffer_format_append(out, "__asm__%s(", kind);
    for (const int clobber : s.clobbers) {
        if (clobber < 0)
            continue;
        common::buffer_format_append(out, "\"");
        if (target == AsmTarget::X64)
            common::buffer_format_append(
                out, "mov $-1, %%%%%s",
                generator->fixed_register(clobber).name);
        else
            common::buffer_format_append(
                out, "mov %s, #-1", generator->fixed_register(clobber).name);
        common::buffer_format_append(out, "\\n\\t\"\n");
        indent(depth + 2);
    }
    for (int k = 0; k < std::ssize(s.steps); k++) {
        if (k)
            indent(depth + 2);
        common::buffer_format_append(out, "\"");
        step(s, s.steps[k]);
        common::buffer_format_append(out, "\\n\\t\"\n");
    }
    if (s.jump >= 0) {
        indent(depth + 2);
        if (target == AsmTarget::X64)
            common::buffer_format_append(
                out, "\"testl $1, %s\\n\\tjnz %%l[L%d]\\n\\t\"\n",
                reference(s.jump, 32), s.label);
        else
            common::buffer_format_append(out,
                                         "\"tbnz %s, #0, %%l[L%d]\\n\\t\"\n",
                                         reference(s.jump, 64), s.label);
    }
    indent(depth + 2);
    common::buffer_format_append(out, ": ");
    const char *separator = "";
    for (int k = 0; k < std::ssize(s.operands); k++)
        if (s.operands[k].output) {
            common::buffer_format_append(out, "%s", separator);
            operand(s, k);
            separator = ", ";
        }
    common::buffer_format_append(out, "\n");
    indent(depth + 2);
    common::buffer_format_append(out, ": ");
    separator = "";
    for (int k = 0; k < std::ssize(s.operands); k++) {
        const Operand &o = s.operands[k];
        if (o.tied) {
            common::buffer_format_append(out, "%s\"%d\"((%s)%s)", separator, k,
                                         type(o.variable), name(o.source));
            separator = ", ";
        } else if (!o.output) {
            common::buffer_format_append(out, "%s", separator);
            operand(s, k);
            separator = ", ";
        }
    }
    common::buffer_format_append(out, "\n");
    indent(depth + 2);
    common::buffer_format_append(out, ": \"cc\"");
    for (const int clobber : s.clobbers)
        if (clobber >= 0)
            common::buffer_format_append(
                out, ", \"%s\"", generator->fixed_register(clobber).name);
    if (s.clobbers_memory)
        common::buffer_format_append(out, ", \"memory\"");
    if (s.jump >= 0)
        common::buffer_format_append(out, "\n%*s: L%d", 4 * (depth + 2), "",
                                     s.label);
    common::buffer_format_append(out, ");\n");
    if (s.jump >= 0) {
        /* (a register variable's value is copied out on both paths) */
        indent(depth);
        common::buffer_format_append(out, "skipped = 0;\n");
        common::buffer_format_append(out, "L%d:;\n", s.label);
    }
    for (int k = 0; k < std::ssize(s.operands); k++) {
        const Operand &o = s.operands[k];
        if (bound(o) && o.output) {
            indent(depth);
            common::buffer_format_append(out, "%s = %s;\n", name(o.variable),
                                         register_variable(k));
        }
    }
    if (s.jump >= 0) {
        indent(depth);
        common::buffer_format_append(out, "if (!skipped)\n");
        assign(depth + 1, s.jump_variable,
               text_format("%s ^ 0x%llxull", value(s.jump_variable),
                           static_cast<unsigned long long>(s.k1)));
        indent(depth);
        common::buffer_format_append(out, "skipped = 1;\n");
    }
    statements(depth, s.body);
    indent(depth - 1);
    common::buffer_format_append(out, "}\n");
}

void Writer::statements(int depth, const common::vector<Statement> &list) const
{
    for (int k = 0; k < std::ssize(list); k++) {
        const Statement &s = list[k];
        switch (s.kind) {
        case StatementKind::Asm:
            asm_statement(depth, s);
            break;
        case StatementKind::Arithmetic:
            assign(depth, s.d,
                   text_format("%s * 0x%llxull + (%s ^ 0x%llxull)", value(s.a),
                               static_cast<unsigned long long>(s.k1),
                               value(s.b),
                               static_cast<unsigned long long>(s.k2)));
            break;
        case StatementKind::Divide:
            assign(depth, s.d,
                   text_format("%s / (%s | 1) + %s %% 1000003 + 0x%llxull",
                               value(s.a), value(s.b), value(s.a),
                               static_cast<unsigned long long>(s.k1)));
            break;
        case StatementKind::Atomic: {
            constexpr std::array<const char *, 4> operations = {
                "fetch_add", "fetch_xor", "fetch_and", "exchange_n"};
            assign(depth, s.d,
                   text_format("__atomic_%s(&memory[%d], %s, __ATOMIC_SEQ_CST)",
                               operations[static_cast<size_t>(s.k1)], s.offset,
                               value(s.a)));
            break;
        }
        case StatementKind::Call:
            assign(depth, s.d,
                   text_format("%s + change(&memory[%d], %s)", value(s.d),
                               s.offset, value(s.a)));
            break;
        case StatementKind::CellCall:
            /* (the variable is read before the call, which may change it) */
            indent(depth);
            common::buffer_format_append(out, "before = %s;\n", value(s.d));
            indent(depth);
            common::buffer_format_append(out, "returned = change(&%s, %s);\n",
                                         name(s.b), value(s.a));
            assign(depth, s.d, "before ^ returned");
            break;
        case StatementKind::Mix:
            assign(depth, s.d,
                   text_format("mix(%s, %s, %s)", value(s.a), value(s.b),
                               value(s.c)));
            break;
        case StatementKind::If:
            indent(depth);
            common::buffer_format_append(out, "if (%s & 0x%llxull) {\n",
                                         value(s.a),
                                         static_cast<unsigned long long>(s.k1));
            statements(depth + 1, s.body);
            indent(depth);
            common::buffer_format_append(out, "}\n");
            break;
        case StatementKind::Loop:
            indent(depth);
            common::buffer_format_append(
                out, "for (int n%d = 0; n%d < %llu; n%d++) {\n", depth, depth,
                static_cast<unsigned long long>(s.k1), depth);
            statements(depth + 1, s.body);
            indent(depth);
            common::buffer_format_append(out, "}\n");
            break;
        }
    }
}

void Writer::definition(int number) const
{
    common::buffer_format_append(
        out, "NI static u64 asm_case_%d(u64 x, u64 *memory, u64 n)\n{\n",
        number);
    for (int k = 0; k < function->live; k++) {
        indent(1);
        const char *alignment = "";
        if (function->variables[k].aligned)
            alignment = " __attribute__((aligned(64)))";
        common::buffer_format_append(out, "%s %s%s;\n", type(k), name(k),
                                     alignment);
    }
    common::buffer_format_append(
        out, "    u64 hash = 0, before, returned;\n    int skipped = 1;\n"
             "    (void)before, (void)returned;\n");
    for (int k = 0; k < function->live; k++)
        assign(1, k, text_format("x * %d + (x >> %d)", 2 * k + 3, k + 1));
    common::buffer_format_append(out, "    for (u64 i = 0; i < n; i++) {\n");
    statements(2, function->body);
    common::buffer_format_append(out, "    }\n");
    for (int k = 0; k < function->live; k++)
        common::buffer_format_append(out, "    hash = hash * 31 + %s;\n",
                                     value(k));
    common::buffer_format_append(out,
                                 "    for (int k = 0; k < 8; k++)\n"
                                 "        hash = hash * 31 + memory[k];\n"
                                 "    (void)skipped;\n    return hash;\n}\n\n");
}

} // namespace

char *asm_shapes_program(AsmTarget target, uint64_t seed)
{
    constexpr int function_count = 8;
    struct Run {
        uint64_t x, n;
    };
    constexpr std::array<Run, 3> runs = {
        {{.x = 1, .n = 1},
         {.x = 0x123456789abcdef1ULL, .n = 3},
         {.x = 0xfffffffffffffff5ULL, .n = 6}}};
    common::Buffer out = {};
    const char *cpu = "x86-64";
    if (target == AsmTarget::Arm64)
        cpu = "aarch64";
    common::buffer_format_append(
        &out,
        "/* Generated by vtest --gen asm-shapes %s %llu: inline asm "
        "constraint shapes, the answers\n"
        " * from the generator's own model "
        "(src/bin/vtest/asm-shapes.cpp).  Exits 0, or with\n"
        " * N + 1 for asm_case_N, the first wrong one. */\n",
        cpu, static_cast<unsigned long long>(seed));
    common::buffer_format_append(
        &out,
        "typedef unsigned char u8;\ntypedef unsigned short u16;\n"
        "typedef unsigned int u32;\ntypedef unsigned long long u64;\n"
        "#define NI __attribute__((noinline))\n\n"
        "static inline u64 bits(double d)\n"
        "{\n    u64 u;\n    __builtin_memcpy(&u, &d, 8);\n    return u;\n}\n\n"
        "static inline double from_bits(u64 u)\n"
        "{\n    double d;\n    __builtin_memcpy(&d, &u, 8);\n    return "
        "d;\n}\n\n"
        "NI static u64 change(u64 *p, u64 x)\n"
        "{\n    u64 previous = *p;\n    *p = (previous ^ x) + 7;\n"
        "    return previous;\n}\n\n"
        "NI static u64 mix(u64 a, u64 b, u64 c)\n"
        "{\n    return (a ^ b * 3) + (c >> 3);\n}\n\n");
    std::array<Function, function_count> functions = {};
    Generator generator;
    generator.target = target;
    generator.random.state = seed * 0xd1342543de82ef95ULL;
    Writer writer;
    writer.target = target;
    writer.generator = &generator;
    writer.out = &out;
    int number = 0;
    for (Function &f : functions) {
        generator.generate(&f);
        writer.function = &f;
        writer.definition(number++);
    }
    common::buffer_format_append(
        &out, "NI static u64 run(u64 (*f)(u64, u64 *, u64), u64 x, u64 n)\n"
              "{\n    u64 memory[8];\n    for (u64 k = 0; k < 8; k++)\n"
              "        memory[k] = x + k * 11;\n"
              "    return f(x, memory, n);\n}\n\nint main(void)\n{\n");
    number = 0;
    for (const Function &f : functions) {
        for (const Run &r : runs)
            common::buffer_format_append(
                &out,
                "    if (run(asm_case_%d, 0x%llxull, %llu) != "
                "0x%llxull)\n        return %d;\n",
                number, static_cast<unsigned long long>(r.x),
                static_cast<unsigned long long>(r.n),
                static_cast<unsigned long long>(answer(target, f, r.x, r.n)),
                number + 1);
        number++;
    }
    common::buffer_format_append(&out, "    return 0;\n}\n");
    return out.p;
}

} // namespace vtest_suite
