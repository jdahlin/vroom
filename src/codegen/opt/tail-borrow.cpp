/*
 * tail-borrow.c: whether a function keeps an address it is passed.  A sibling call needs that no
 * address in the caller's frame is live (the prepass's CODEGEN_NODE_FRAME_EXPOSED); passing
 * `&local` to a callee that only reads and writes through it during the call leaves none, whether
 * that callee is inlined or called.  The proof is on the callee's source: every use of the
 * parameter must be one of those listed here, anything else (stored, returned, compared, cast to
 * an integer, an asm or builtin operand, an unknown node) counts as kept.  The body must be the
 * one that runs: not a weak function, nor an external one another module can interpose.
 *
 * A "derived" expression has the parameter's address or one inside its object; a "rooted" lvalue
 * is an object (part) that a derived expression points to.
 */
#include <array>
#include "../codegen-internal.h"
#include "common/span.h"
namespace codegen
{

enum { EmBorrowDepthMax = 8 };

struct EmBorrow {
    cc::Context *c;
    uint32_t parameter;
    int depth;
    bool *
        returns; /* set when the callee returns a derived value; NULL: it may not */
    uint32_t body; /* the function's */
    bool
        table; /* parameter is not the pointer but a local array holding such pointers */
};

static bool em_borrow_derived(EmBorrow *borrow, uint32_t n);
static int em_borrow_memory_kind(cc::Context *c, uint32_t callee, uint32_t ref);
static bool em_borrow_ok(EmBorrow *em_borrow, uint32_t n);
static bool em_borrow_effect(EmBorrow *b, uint32_t n);
static bool em_borrow_call(EmBorrow *b_borrow, uint32_t n, bool dropped);
static bool em_borrow_rooted(EmBorrow *b_em_borrow, uint32_t n);
static bool em_borrow_parts(EmBorrow *borrow, uint32_t n);
static bool em_parameter_borrows(cc::Context *c, uint32_t fn, uint32_t i,
                                 int depth, bool *returns);

/* a direct call's value is derived: an argument is, and its callee may return it */
static bool em_borrow_call_derived(EmBorrow *b_arg, uint32_t n)
{
    cc::Context *c = b_arg->c;
    const cc::Node *x = N(n);
    uint32_t ref = 0, callee = codegen_call_direct_callee(c, x->a, &ref);

    if (!callee || em_borrow_memory_kind(c, callee, ref))
        return false;
    for (uint32_t i = 0; i < x->c; i++) {
        bool returned = false;

        if (em_borrow_derived(b_arg, c->lists[x->b + i]) &&
            em_parameter_borrows(c, callee, i, b_arg->depth + 1, &returned) &&
            returned)
            return true;
    }
    return false;
}

/* n is an element of the tracked table */
static bool em_borrow_element(const EmBorrow *borrow, uint32_t n)
{
    cc::Context *c = borrow->c;
    const cc::Node *x = N(n);

    return borrow->table && x->op == cc::AstNodeIndex &&
           N(x->a)->op == cc::AstNodeCast &&
           N(x->a)->aux == cc::AstCastArrayDecay &&
           N(N(x->a)->a)->op == cc::AstNodeVariable &&
           N(N(x->a)->a)->a == borrow->parameter;
}

static bool em_borrow_derived(EmBorrow *borrow, uint32_t n)
{
    cc::Context *c = borrow->c;
    const cc::Node *x = nullptr;

    if (!n)
        return false;
    x = N(n);
    if (em_borrow_element(borrow, n))
        return true;
    switch (x->op) {
    case cc::AstNodeVariable:
        return !borrow->table && x->a == borrow->parameter;
    case cc::AstNodeCast:
        if (x->aux == cc::AstCastNop || x->aux == cc::AstCastPointerToPointer)
            return em_borrow_derived(borrow, x->a);
        if (x->aux == cc::AstCastArrayDecay ||
            x->aux == cc::AstCastVectorAddress)
            return em_borrow_rooted(borrow, x->a);
        return false;
    case cc::AstNodeAddress:
        return em_borrow_rooted(borrow, x->a);
    case cc::AstNodeBinary: /* pointer arithmetic */
        return (x->aux == lex::LexTokenPlus || x->aux == lex::LexTokenMinus) &&
               codegen_type_is_pointer(c, x->ty) &&
               (em_borrow_derived(borrow, x->a) ||
                em_borrow_derived(borrow, x->b));
    case cc::AstNodeConditional:
        return em_borrow_derived(borrow, x->b) ||
               em_borrow_derived(borrow, x->c);
    case cc::AstNodeComma:
        return em_borrow_derived(borrow, x->b);
    case cc::AstNodeCall:
        return em_borrow_call_derived(borrow, n);
    default:
        return false;
    }
}

static bool em_borrow_rooted(EmBorrow *borrow, uint32_t n)
{
    cc::Context *c = borrow->c;
    const cc::Node *x = nullptr;

    if (!n)
        return false;
    x = N(n);
    switch (x->op) {
    case cc::AstNodeDereference:
        return em_borrow_derived(borrow, x->a);
    case cc::AstNodeMember:
        return em_borrow_rooted(borrow, x->a);
    case cc::AstNodeIndex:
        return em_borrow_derived(borrow, x->a) ||
               em_borrow_rooted(borrow, x->a);
    case cc::AstNodeCast:
        return x->aux == cc::AstCastNop && em_borrow_rooted(borrow, x->a);
    case cc::AstNodeConditional:
        return em_borrow_rooted(borrow, x->b) || em_borrow_rooted(borrow, x->c);
    case cc::AstNodeComma:
        return em_borrow_rooted(borrow, x->b);
    default:
        return false;
    }
}

/* the uses inside a derived expression or rooted lvalue n, which is itself used as allowed */
static bool em_borrow_parts(EmBorrow *borrow, uint32_t n)
{
    cc::Context *c = borrow->c;
    const cc::Node *x = N(n);

    if (em_borrow_element(borrow, n))
        return em_borrow_ok(borrow, x->b);
    switch (x->op) {
    case cc::AstNodeVariable:
        return true;
    case cc::AstNodeCast:
    case cc::AstNodeAddress:
    case cc::AstNodeDereference:
    case cc::AstNodeMember:
        if (em_borrow_derived(borrow, x->a) || em_borrow_rooted(borrow, x->a))
            return em_borrow_parts(borrow, x->a);
        return em_borrow_ok(borrow, x->a);
    case cc::AstNodeIndex:
    case cc::AstNodeBinary: {
        std::array<uint32_t, 2> side = {x->a, x->b};

        for (auto entry : side) {
            bool inside = em_borrow_derived(borrow, entry) ||
                          em_borrow_rooted(borrow, entry);

            if (inside) {
                if (!em_borrow_parts(borrow, entry))
                    return false;
            } else if (!em_borrow_ok(borrow, entry))
                return false;
        }
        return true;
    }
    case cc::AstNodeConditional:
    case cc::AstNodeComma: {
        std::array<uint32_t, 2> side = {x->b, x->c};
        int sides = 2;

        if (x->op == cc::AstNodeComma)
            side[0] = x->b, sides = 1;
        if (x->op == cc::AstNodeComma && !em_borrow_effect(borrow, x->a))
            return false;
        if (x->op == cc::AstNodeConditional &&
            (!x->b || !em_borrow_ok(borrow, x->a)))
            return false;
        for (auto item : common::vspan(side.data(), sides)) {
            bool inside = em_borrow_derived(borrow, item) ||
                          em_borrow_rooted(borrow, item);

            if (inside) {
                if (!em_borrow_parts(borrow, item))
                    return false;
            } else if (!em_borrow_ok(borrow, item))
                return false;
        }
        return true;
    }
    case cc::AstNodeCall:
        return em_borrow_call(borrow, n, false);
    default:
        return false;
    }
}

/* n's value, if derived, is dropped */
static bool em_borrow_discarded(EmBorrow *borrow, uint32_t n)
{
    if (n && em_borrow_derived(borrow, n))
        return em_borrow_parts(borrow, n);
    return em_borrow_ok(borrow, n);
}

/* the C library's memcpy, memmove and memset, by name or as builtins: they keep neither
   pointer, and return the first.  0: another function */
static int em_borrow_memory_kind(cc::Context *c, uint32_t callee, uint32_t ref)
{
    int kind = 0;

    if (!callee) {
        if (ref && CODEGEN_REFERENCE_KIND(ref) == CodegenReferenceName)
            kind = cc::builtin_library_kind(CODEGEN_REFERENCE_INDEX(ref));
    } else if (!(c->syms[callee].flags & cc::AstSymbolFlagDefined) &&
               c->syms[callee].sc != cc::AstStorageStatic) {
        if (CODEGEN_IDENTIFIER_IS(c->syms[callee].name, "memcpy") ||
            CODEGEN_IDENTIFIER_IS(c->syms[callee].name, "memmove"))
            kind = cc::CcLibraryKindMemcpy;
        if (CODEGEN_IDENTIFIER_IS(c->syms[callee].name, "memset"))
            kind = cc::CcLibraryKindMemset;
    }
    if (kind == cc::CcLibraryKindMemcpy || kind == cc::CcLibraryKindMemmove ||
        kind == cc::CcLibraryKindMemset)
        return kind;
    return 0;
}

static bool em_borrow_call(EmBorrow *borrow, uint32_t n, bool dropped)
{
    cc::Context *c = borrow->c;
    const cc::Node *x = N(n);
    uint32_t ref = 0, callee = codegen_call_direct_callee(c, x->a, &ref);
    int kind = em_borrow_memory_kind(c, callee, ref);

    if (!em_borrow_ok(borrow, x->a))
        return false;
    for (uint32_t i = 0; i < x->c; i++) {
        uint32_t a = c->lists[x->b + i];
        bool borrowed = false;

        if (!em_borrow_derived(borrow, a)) {
            if (!em_borrow_ok(borrow, a))
                return false;
            continue;
        }
        if (kind)
            borrowed = i == 1 || (i == 0 && dropped);
        else if (callee) {
            bool returned = false;

            /* (a returned address: the call is then derived itself, and its own use decides) */
            borrowed = em_parameter_borrows(c, callee, i, borrow->depth + 1,
                                            &returned);
        }
        if (!borrowed || !em_borrow_parts(borrow, a))
            return false;
    }
    return true;
}

/* an expression whose value nothing reads */
static bool em_borrow_effect(EmBorrow *borrow, uint32_t n)
{
    cc::Context *c = borrow->c;

    if (!n)
        return true;
    if (N(n)->op == cc::AstNodeCall)
        return em_borrow_call(borrow, n, true);
    if (N(n)->op == cc::AstNodeCast && N(n)->aux == cc::AstCastVoid)
        return em_borrow_effect(borrow, N(n)->a);
    return em_borrow_discarded(borrow, n);
}

static bool em_borrow_list(EmBorrow *borrow, uint32_t first, uint32_t count,
                           uint32_t step, uint32_t at)
{
    cc::Context *c = borrow->c;

    for (uint32_t i = 0; i < count; i++)
        if (!em_borrow_ok(borrow, c->lists[first + step * i + at]))
            return false;
    return true;
}

/* the declaration of a local that takes a derived value: a pointer or reference, or an array
   of them, whose own uses keep it inside the function too */
static bool em_borrow_declaration(EmBorrow *borrow, const cc::Node *x)
{
    cc::Context *c = borrow->c;
    const cc::Sym *y = &c->syms[x->a];
    const cc::Node *init = nullptr;
    bool table = false;

    if (y->kind == cc::AstSymbolVariable &&
        (T(c, y->ty)->flags & cc::AstTypeFlagVla))
        return false;
    if (!x->b)
        return true;
    init = N(x->b);
    if (init->op == cc::AstNodeInitializer && init->aux == 1) {
        for (uint32_t i = 0; i < init->c; i++) {
            uint32_t value = c->lists[init->b + 3 * i + 2];
            bool inside = em_borrow_derived(borrow, value);

            table |= inside;
            if (inside) {
                if (!em_borrow_parts(borrow, value))
                    return false;
            } else if (!em_borrow_ok(borrow, value))
                return false;
        }
        if (!table)
            return true;
    } else if (!em_borrow_derived(borrow, x->b))
        return em_borrow_ok(borrow, x->b);
    else if (!codegen_type_is_pointer(c, y->ty) ||
             !em_borrow_parts(borrow, x->b))
        return false;
    if (y->kind != cc::AstSymbolVariable || y->sc == cc::AstStorageStatic ||
        y->sc == cc::AstStorageExtern || y->depth == 0 ||
        codegen_symbol_attributes(c, x->a)->cleanup ||
        borrow->depth >= EmBorrowDepthMax)
        return false;

    EmBorrow em_borrow = {.c = c,
                          .parameter = x->a,
                          .depth = borrow->depth + 1,
                          .returns = borrow->returns,
                          .body = borrow->body,
                          .table = table};

    return em_borrow_ok(&em_borrow, borrow->body);
}

/* every use of the parameter in n keeps the address inside the call */
static bool em_borrow_ok(EmBorrow *borrow, uint32_t n)
{
    cc::Context *c = borrow->c;
    const cc::Node *x = nullptr;

    if (!n)
        return true;
    x = N(n);
    switch (x->op) {
    case cc::AstNodeNumber:
    case cc::AstNodeFloatNumber:
    case cc::AstNodeBitintNumber:
    case cc::AstNodeString:
    case cc::AstNodeZero:
    case cc::AstNodeBreak:
    case cc::AstNodeContinue:
    case cc::AstNodeGoto:
        return true;
    case cc::AstNodeVariable:
        return x->a != borrow->parameter;
    case cc::AstNodeDereference:
    case cc::AstNodeMember:
    case cc::AstNodeIndex:
        if (em_borrow_rooted(borrow, n)) /* a load: the value is not derived */
            return em_borrow_parts(borrow, n);
        if (x->op == cc::AstNodeIndex)
            return em_borrow_ok(borrow, x->a) && em_borrow_ok(borrow, x->b);
        return em_borrow_ok(borrow, x->a);
    case cc::AstNodeAddress:
        return !em_borrow_rooted(borrow, x->a) && em_borrow_ok(borrow, x->a);
    case cc::AstNodeCast:
        if (x->aux == cc::AstCastVoid)
            return em_borrow_effect(borrow, x->a);
        if ((x->aux == cc::AstCastArrayDecay ||
             x->aux == cc::AstCastVectorAddress) &&
            em_borrow_rooted(borrow, x->a))
            return false;
        return em_borrow_ok(borrow, x->a);
    case cc::AstNodeCall: /* (a derived result is not to be used here) */
        return !em_borrow_call_derived(borrow, n) &&
               em_borrow_call(borrow, n, false);
    case cc::AstNodeBuiltin:
        return em_borrow_list(borrow, x->b, x->c, 1, 0);
    case cc::AstNodeCallInto: /* the callee sees the object's address */
        return !em_borrow_rooted(borrow, x->a) && em_borrow_ok(borrow, x->a) &&
               em_borrow_ok(borrow, x->b);
    case cc::AstNodeAssign:
    case cc::AstNodePreIncrement:
    case cc::AstNodePreDecrement:
    case cc::AstNodePostIncrement:
    case cc::AstNodePostDecrement:
        if (em_borrow_rooted(borrow, x->a)) { /* a store through it */
            if (!em_borrow_parts(borrow, x->a))
                return false;
        } else if (!em_borrow_ok(borrow, x->a))
            return false;
        if (x->op == cc::AstNodeAssign)
            return em_borrow_ok(borrow, x->b);
        return true;
    case cc::AstNodeUnary:
    case cc::AstNodeStatementExpression:
    case cc::AstNodeCompoundLiteral:
        return em_borrow_ok(borrow, x->a);
    case cc::AstNodeReturn:
        if (!em_borrow_derived(borrow, x->a))
            return em_borrow_ok(borrow, x->a);
        if (!borrow->returns)
            return false;
        *borrow->returns = true;
        return em_borrow_parts(borrow, x->a);
    case cc::AstNodeBinary:
    case cc::AstNodeLogicalAnd:
    case cc::AstNodeLogicalOr:
    case cc::AstNodeComplex:
    case cc::AstNodeWhile:
    case cc::AstNodeDo:
    case cc::AstNodeSwitch:
        return em_borrow_ok(borrow, x->a) && em_borrow_ok(borrow, x->b);
    case cc::AstNodeComma:
        return em_borrow_effect(borrow, x->a) && em_borrow_ok(borrow, x->b);
    case cc::AstNodeConditional:
    case cc::AstNodeIf:
        return em_borrow_ok(borrow, x->a) && em_borrow_ok(borrow, x->b) &&
               em_borrow_ok(borrow, x->c);
    case cc::AstNodeFor:
        return em_borrow_ok(borrow, x->a) && em_borrow_ok(borrow, x->b) &&
               em_borrow_ok(borrow, c->lists[x->c]) &&
               em_borrow_ok(borrow, c->lists[x->c + 1]);
    case cc::AstNodeCase:
    case cc::AstNodeDefault:
    case cc::AstNodeLabel:
        return em_borrow_ok(borrow, x->c);
    case cc::AstNodeExpression:
        return em_borrow_effect(borrow, x->a);
    case cc::AstNodeDeclaration:
        return em_borrow_declaration(borrow, x);
    case cc::AstNodeBlock:
        return em_borrow_list(borrow, x->b, x->c, 1, 0);
    case cc::AstNodeInitializer:
        if (x->aux == 1)
            return em_borrow_list(borrow, x->b, x->c, 3, 2);
        return em_borrow_list(borrow, x->b, x->c, 1, 0);
    default:
        return false;
    }
}

/* the body is the one calls reach: internal linkage, or C++'s inline functions and template
   instances, whose definitions are the same everywhere ([basic.def.odr]); not a weak one that
   asks to be replaced (the C++ front end marks those noinline too).  C's external inline may
   have another definition in another unit */
static bool em_borrow_definition_is_final(const cc::Sym *y)
{
    if (y->sc == cc::AstStorageStatic)
        return true;
    if ((y->flags & cc::AstSymbolFlagWeak) &&
        (y->flags & cc::AstSymbolFlagNoinline))
        return false;
    return y->flags & cc::AstSymbolFlagLinkonce;
}

/*
 * em_parameter_borrows's answers, per thread for one codegen round (serial): a callee's
 * parameter is proved once per depth, not again for each call that reaches it (half of
 * V8's compiler/pipeline.cc's compile time went to proving the same callees again).  The
 * proof is a function of the AST, the depth it starts at and whether a returned value is
 * allowed; an entry holds both of its outcomes.
 */
namespace
{
struct BorrowAnswer {
    uint64_t key; /* 0: empty */
    bool borrows, returned;
};
thread_local BorrowAnswer *em_borrow_answers;
thread_local size_t em_borrow_answer_capacity, em_borrow_answer_count;
thread_local uint64_t em_borrow_answer_serial;

uint64_t em_borrow_answer_key(uint32_t fn, uint32_t i, int depth,
                              bool with_returns)
{
    return (uint64_t{fn} << 32 | uint64_t{i & 0xffffff} << 8 |
            static_cast<uint64_t>(depth) << 1 | uint64_t{with_returns}) +
           1;
}

BorrowAnswer *em_borrow_answer_slot(uint64_t key)
{
    size_t mask = em_borrow_answer_capacity - 1;
    size_t at = static_cast<size_t>((key * 0x9e3779b97f4a7c15ULL) >> 20) & mask;
    while (em_borrow_answers[at].key && em_borrow_answers[at].key != key)
        at = (at + 1) & mask;
    return &em_borrow_answers[at];
}

void em_borrow_answer_keep(uint64_t key, bool borrows, bool returned)
{
    if (2 * (em_borrow_answer_count + 1) > em_borrow_answer_capacity) {
        BorrowAnswer *old = em_borrow_answers;
        size_t old_capacity = em_borrow_answer_capacity;
        size_t selected = 1024;
        if (old_capacity)
            selected = 2 * old_capacity;
        em_borrow_answers = static_cast<BorrowAnswer *>(
            calloc(selected, sizeof *em_borrow_answers));
        if (!em_borrow_answers)
            common::out_of_memory();
        em_borrow_answer_capacity = selected;
        for (size_t j = 0; j < old_capacity; j++)
            if (old[j].key)
                *em_borrow_answer_slot(old[j].key) = old[j];
        free(old);
    }
    BorrowAnswer *slot = em_borrow_answer_slot(key);
    if (!slot->key)
        em_borrow_answer_count++;
    *slot = BorrowAnswer{.key = key, .borrows = borrows, .returned = returned};
}

bool em_parameter_borrows_proof(cc::Context *c, uint32_t fn, uint32_t i,
                                int depth, bool *returns);
} // namespace

/* parameter i of fn holds an address only during the call; with returns, fn may also return a
   derived value, which *returns then tells */
static bool em_parameter_borrows(cc::Context *c, uint32_t fn, uint32_t i,
                                 int depth, bool *returns)
{
    uint64_t key = em_borrow_answer_key(fn, i, depth, returns != nullptr);
    if (em_borrow_answer_capacity) {
        const BorrowAnswer *known = em_borrow_answer_slot(key);
        if (known->key == key) {
            if (returns && known->returned)
                *returns = true;
            return known->borrows;
        }
    }
    bool returned = false;
    bool *into = nullptr;
    if (returns)
        into = &returned;
    bool borrows = em_parameter_borrows_proof(c, fn, i, depth, into);
    em_borrow_answer_keep(key, borrows, returned);
    if (returns && returned)
        *returns = true;
    return borrows;
}

namespace
{
bool em_parameter_borrows_proof(cc::Context *c, uint32_t fn, uint32_t i,
                                int depth, bool *returns)
{
    const cc::Sym *y = &c->syms[fn];
    const cc::Node *body = nullptr;

    if (depth > EmBorrowDepthMax || y->kind != cc::AstSymbolFunction ||
        !(y->flags & cc::AstSymbolFlagDefined) || !y->body ||
        !em_borrow_definition_is_final(y) ||
        codegen_symbol_attributes(c, fn)->ifunc ||
        (T(c, y->ty)->flags &
         (cc::AstTypeFlagVariadic | cc::AstTypeFlagNoPrototype)))
        return false;
    body = N(y->body);
    if (i >= body->aux)
        return false;

    EmBorrow borrow = {.c = c,
                       .parameter = c->lists[body->a + i],
                       .depth = depth,
                       .returns = returns,
                       .body = y->body,
                       .table = false};

    if (!codegen_type_is_pointer(c, c->syms[borrow.parameter].ty) ||
        codegen_symbol_attributes(c, borrow.parameter)->cleanup)
        return false;
    return em_borrow_ok(&borrow, y->body);
}
} // namespace

/* call argument i of a direct call to fn: an address it holds only during the call.  Returns
   the node that takes the address (an address-of or a decay), else 0 */
VPRIV uint32_t em_argument_borrowed(cc::Context *c, uint64_t serial,
                                    uint32_t fn, uint32_t i, uint32_t arg)
{
    uint32_t n = arg;

    /* (another round's answers are of another AST) */
    if (em_borrow_answer_serial != serial) {
        em_borrow_answer_serial = serial;
        if (em_borrow_answer_capacity)
            memset(em_borrow_answers, 0,
                   em_borrow_answer_capacity * sizeof *em_borrow_answers);
        em_borrow_answer_count = 0;
    }

    while (N(n)->op == cc::AstNodeCast &&
           (N(n)->aux == cc::AstCastNop ||
            N(n)->aux == cc::AstCastPointerToPointer))
        n = N(n)->a;
    if (N(n)->op != cc::AstNodeAddress &&
        !(N(n)->op == cc::AstNodeCast &&
          (N(n)->aux == cc::AstCastArrayDecay ||
           N(n)->aux == cc::AstCastVectorAddress)))
        return 0;
    if (!em_parameter_borrows(c, fn, i, 0, nullptr))
        return 0;
    return n;
}
} // namespace codegen
