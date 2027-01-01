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
module;

#include <array>
#include <stdint.h>

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

static constexpr int EmBorrowDepthMax = 8;

struct EmBorrow {
    cc::Unit *c;
    uint32_t parameter;
    int depth;
    bool *
        returns; /* set when the callee returns a derived value; NULL: it may not */
    uint32_t body; /* the function's */
    bool
        table; /* parameter is not the pointer but a local array holding such pointers */
};

static bool em_borrow_derived(EmBorrow *borrow, uint32_t n);
static cc::LibraryKind em_borrow_memory_kind(cc::Unit *c, uint32_t callee,
                                             uint32_t ref);
static bool em_borrow_ok(EmBorrow *em_borrow, uint32_t n);
static bool em_borrow_effect(EmBorrow *b, uint32_t n);
static bool em_borrow_call(EmBorrow *b_borrow, uint32_t n, bool dropped);
static bool em_borrow_rooted(EmBorrow *b_em_borrow, uint32_t n);
static bool em_borrow_parts(EmBorrow *borrow, uint32_t n);
static bool em_parameter_borrows(cc::Unit *c, uint32_t fn, uint32_t i,
                                 int depth, bool *returns);

/* a direct call's value is derived: an argument is, and its callee may return it */
static bool em_borrow_call_derived(EmBorrow *b_arg, uint32_t n)
{
    cc::Unit *c = b_arg->c;
    const cc::Node *x = ast_node(c, n);
    uint32_t ref = 0, callee = codegen_call_direct_callee(c, x->a, &ref);

    if (!callee ||
        em_borrow_memory_kind(c, callee, ref) != cc::LibraryKind::Other)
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
    cc::Unit *c = borrow->c;
    const cc::Node *x = ast_node(c, n);

    return borrow->table && x->op == cc::AstNodeKind::Index &&
           ast_node(c, x->a)->op == cc::AstNodeKind::Cast &&
           ast_node(c, x->a)->cast_kind() == cc::AstCastKind::ArrayDecay &&
           ast_node(c, ast_node(c, x->a)->a)->op == cc::AstNodeKind::Variable &&
           ast_node(c, ast_node(c, x->a)->a)->a == borrow->parameter;
}

static bool em_borrow_derived(EmBorrow *borrow, uint32_t n)
{
    cc::Unit *c = borrow->c;
    const cc::Node *x = nullptr;

    if (!n)
        return false;
    x = ast_node(c, n);
    if (em_borrow_element(borrow, n))
        return true;
    switch (x->op) {
    case cc::AstNodeKind::Variable:
        return !borrow->table && x->a == borrow->parameter;
    case cc::AstNodeKind::Cast:
        if (x->cast_kind() == cc::AstCastKind::Nop ||
            x->cast_kind() == cc::AstCastKind::PointerToPointer)
            return em_borrow_derived(borrow, x->a);
        if (x->cast_kind() == cc::AstCastKind::ArrayDecay ||
            x->cast_kind() == cc::AstCastKind::VectorAddress)
            return em_borrow_rooted(borrow, x->a);
        return false;
    case cc::AstNodeKind::Address:
        return em_borrow_rooted(borrow, x->a);
    case cc::AstNodeKind::Binary: /* pointer arithmetic */
        return (x->aux == lex::LexTokenPlus || x->aux == lex::LexTokenMinus) &&
               codegen_type_is_pointer(c, x->ty) &&
               (em_borrow_derived(borrow, x->a) ||
                em_borrow_derived(borrow, x->b));
    case cc::AstNodeKind::Conditional:
        return em_borrow_derived(borrow, x->b) ||
               em_borrow_derived(borrow, x->c);
    case cc::AstNodeKind::Comma:
        return em_borrow_derived(borrow, x->b);
    case cc::AstNodeKind::Call:
        return em_borrow_call_derived(borrow, n);
    default:
        return false;
    }
}

static bool em_borrow_rooted(EmBorrow *borrow, uint32_t n)
{
    cc::Unit *c = borrow->c;
    const cc::Node *x = nullptr;

    if (!n)
        return false;
    x = ast_node(c, n);
    switch (x->op) {
    case cc::AstNodeKind::Dereference:
        return em_borrow_derived(borrow, x->a);
    case cc::AstNodeKind::Member:
        return em_borrow_rooted(borrow, x->a);
    case cc::AstNodeKind::Index:
        return em_borrow_derived(borrow, x->a) ||
               em_borrow_rooted(borrow, x->a);
    case cc::AstNodeKind::Cast:
        return x->cast_kind() == cc::AstCastKind::Nop &&
               em_borrow_rooted(borrow, x->a);
    case cc::AstNodeKind::Conditional:
        return em_borrow_rooted(borrow, x->b) || em_borrow_rooted(borrow, x->c);
    case cc::AstNodeKind::Comma:
        return em_borrow_rooted(borrow, x->b);
    default:
        return false;
    }
}

/* the uses inside a derived expression or rooted lvalue n, which is itself used as allowed */
static bool em_borrow_parts(EmBorrow *borrow, uint32_t n)
{
    cc::Unit *c = borrow->c;
    const cc::Node *x = ast_node(c, n);

    if (em_borrow_element(borrow, n))
        return em_borrow_ok(borrow, x->b);
    switch (x->op) {
    case cc::AstNodeKind::Variable:
        return true;
    case cc::AstNodeKind::Cast:
    case cc::AstNodeKind::Address:
    case cc::AstNodeKind::Dereference:
    case cc::AstNodeKind::Member:
        if (em_borrow_derived(borrow, x->a) || em_borrow_rooted(borrow, x->a))
            return em_borrow_parts(borrow, x->a);
        return em_borrow_ok(borrow, x->a);
    case cc::AstNodeKind::Index:
    case cc::AstNodeKind::Binary: {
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
    case cc::AstNodeKind::Conditional:
    case cc::AstNodeKind::Comma: {
        std::array<uint32_t, 2> side = {x->b, x->c};
        int sides = 2;

        if (x->op == cc::AstNodeKind::Comma)
            side[0] = x->b, sides = 1;
        if (x->op == cc::AstNodeKind::Comma && !em_borrow_effect(borrow, x->a))
            return false;
        if (x->op == cc::AstNodeKind::Conditional &&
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
    case cc::AstNodeKind::Call:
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
   pointer, and return the first.  Other: another function */
static cc::LibraryKind em_borrow_memory_kind(cc::Unit *c, uint32_t callee,
                                             uint32_t ref)
{
    cc::LibraryKind kind{};

    if (!callee) {
        if (ref && reference_kind(ref) == CodegenReferenceName)
            kind = cc::builtin_library_kind(reference_index(ref));
    } else if (!(c->syms[callee].flags & cc::AstSymbolFlagDefined) &&
               c->syms[callee].sc != cc::AstStorageClass::Static) {
        if (codegen_identifier_is(c->syms[callee].name, "memcpy") ||
            codegen_identifier_is(c->syms[callee].name, "memmove"))
            kind = cc::LibraryKind::Memcpy;
        if (codegen_identifier_is(c->syms[callee].name, "memset"))
            kind = cc::LibraryKind::Memset;
    }
    if (kind == cc::LibraryKind::Memcpy || kind == cc::LibraryKind::Memmove ||
        kind == cc::LibraryKind::Memset)
        return kind;
    return cc::LibraryKind::Other;
}

static bool em_borrow_call(EmBorrow *borrow, uint32_t n, bool dropped)
{
    cc::Unit *c = borrow->c;
    const cc::Node *x = ast_node(c, n);
    uint32_t ref = 0, callee = codegen_call_direct_callee(c, x->a, &ref);
    cc::LibraryKind kind = em_borrow_memory_kind(c, callee, ref);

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
        if (kind != cc::LibraryKind::Other)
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
    cc::Unit *c = borrow->c;

    if (!n)
        return true;
    if (ast_node(c, n)->op == cc::AstNodeKind::Call)
        return em_borrow_call(borrow, n, true);
    if (ast_node(c, n)->op == cc::AstNodeKind::Cast &&
        ast_node(c, n)->cast_kind() == cc::AstCastKind::Void)
        return em_borrow_effect(borrow, ast_node(c, n)->a);
    return em_borrow_discarded(borrow, n);
}

static bool em_borrow_list(EmBorrow *borrow, uint32_t first, uint32_t count,
                           uint32_t step, uint32_t at)
{
    cc::Unit *c = borrow->c;

    for (uint32_t i = 0; i < count; i++)
        if (!em_borrow_ok(borrow, c->lists[first + step * i + at]))
            return false;
    return true;
}

/* the declaration of a local that takes a derived value: a pointer or reference, or an array
   of them, whose own uses keep it inside the function too */
static bool em_borrow_declaration(EmBorrow *borrow, const cc::Node *x)
{
    cc::Unit *c = borrow->c;
    const cc::Sym *y = &c->syms[x->a];
    const cc::Node *init = nullptr;
    bool table = false;

    if (y->kind == cc::AstSymbolKind::Variable &&
        (ast_type(c, y->ty)->flags & cc::AstTypeFlagVla))
        return false;
    if (!x->b)
        return true;
    init = ast_node(c, x->b);
    if (init->op == cc::AstNodeKind::Initializer && init->aux == 1) {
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
    if (y->kind != cc::AstSymbolKind::Variable ||
        y->sc == cc::AstStorageClass::Static ||
        y->sc == cc::AstStorageClass::Extern || y->depth == 0 ||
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
    cc::Unit *c = borrow->c;
    const cc::Node *x = nullptr;

    if (!n)
        return true;
    x = ast_node(c, n);
    switch (x->op) {
    case cc::AstNodeKind::Number:
    case cc::AstNodeKind::FloatNumber:
    case cc::AstNodeKind::BitintNumber:
    case cc::AstNodeKind::String:
    case cc::AstNodeKind::Zero:
    case cc::AstNodeKind::Break:
    case cc::AstNodeKind::Continue:
    case cc::AstNodeKind::Goto:
        return true;
    case cc::AstNodeKind::Variable:
        return x->a != borrow->parameter;
    case cc::AstNodeKind::Dereference:
    case cc::AstNodeKind::Member:
    case cc::AstNodeKind::Index:
        if (em_borrow_rooted(borrow, n)) /* a load: the value is not derived */
            return em_borrow_parts(borrow, n);
        if (x->op == cc::AstNodeKind::Index)
            return em_borrow_ok(borrow, x->a) && em_borrow_ok(borrow, x->b);
        return em_borrow_ok(borrow, x->a);
    case cc::AstNodeKind::Address:
        return !em_borrow_rooted(borrow, x->a) && em_borrow_ok(borrow, x->a);
    case cc::AstNodeKind::Cast:
        if (x->cast_kind() == cc::AstCastKind::Void)
            return em_borrow_effect(borrow, x->a);
        if ((x->cast_kind() == cc::AstCastKind::ArrayDecay ||
             x->cast_kind() == cc::AstCastKind::VectorAddress) &&
            em_borrow_rooted(borrow, x->a))
            return false;
        return em_borrow_ok(borrow, x->a);
    case cc::AstNodeKind::Call: /* (a derived result is not to be used here) */
        return !em_borrow_call_derived(borrow, n) &&
               em_borrow_call(borrow, n, false);
    case cc::AstNodeKind::Builtin:
        return em_borrow_list(borrow, x->b, x->c, 1, 0);
    case cc::AstNodeKind::CallInto: /* the callee sees the object's address */
        return !em_borrow_rooted(borrow, x->a) && em_borrow_ok(borrow, x->a) &&
               em_borrow_ok(borrow, x->b);
    case cc::AstNodeKind::Assign:
    case cc::AstNodeKind::PreIncrement:
    case cc::AstNodeKind::PreDecrement:
    case cc::AstNodeKind::PostIncrement:
    case cc::AstNodeKind::PostDecrement:
        if (em_borrow_rooted(borrow, x->a)) { /* a store through it */
            if (!em_borrow_parts(borrow, x->a))
                return false;
        } else if (!em_borrow_ok(borrow, x->a))
            return false;
        if (x->op == cc::AstNodeKind::Assign)
            return em_borrow_ok(borrow, x->b);
        return true;
    case cc::AstNodeKind::Unary:
    case cc::AstNodeKind::StatementExpression:
    case cc::AstNodeKind::CompoundLiteral:
        return em_borrow_ok(borrow, x->a);
    case cc::AstNodeKind::Return:
        if (!em_borrow_derived(borrow, x->a))
            return em_borrow_ok(borrow, x->a);
        if (!borrow->returns)
            return false;
        *borrow->returns = true;
        return em_borrow_parts(borrow, x->a);
    case cc::AstNodeKind::Binary:
    case cc::AstNodeKind::LogicalAnd:
    case cc::AstNodeKind::LogicalOr:
    case cc::AstNodeKind::Complex:
    case cc::AstNodeKind::While:
    case cc::AstNodeKind::Do:
    case cc::AstNodeKind::Switch:
        return em_borrow_ok(borrow, x->a) && em_borrow_ok(borrow, x->b);
    case cc::AstNodeKind::Comma:
        return em_borrow_effect(borrow, x->a) && em_borrow_ok(borrow, x->b);
    case cc::AstNodeKind::Conditional:
    case cc::AstNodeKind::If:
        return em_borrow_ok(borrow, x->a) && em_borrow_ok(borrow, x->b) &&
               em_borrow_ok(borrow, x->c);
    case cc::AstNodeKind::For:
        return em_borrow_ok(borrow, x->a) && em_borrow_ok(borrow, x->b) &&
               em_borrow_ok(borrow, c->lists[x->c]) &&
               em_borrow_ok(borrow, c->lists[x->c + 1]);
    case cc::AstNodeKind::Case:
    case cc::AstNodeKind::Default:
    case cc::AstNodeKind::Label:
        return em_borrow_ok(borrow, x->c);
    case cc::AstNodeKind::Expression:
        return em_borrow_effect(borrow, x->a);
    case cc::AstNodeKind::Declaration:
        return em_borrow_declaration(borrow, x);
    case cc::AstNodeKind::Block:
        return em_borrow_list(borrow, x->b, x->c, 1, 0);
    case cc::AstNodeKind::Initializer:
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
    if (y->sc == cc::AstStorageClass::Static)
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
    bool borrows, returned;
};
thread_local common::unordered_map<uint64_t, BorrowAnswer> em_borrow_answers;
thread_local uint64_t em_borrow_answer_serial;

uint64_t em_borrow_answer_key(uint32_t fn, uint32_t i, int depth,
                              bool with_returns)
{
    return uint64_t{fn} << 32 | uint64_t{i & 0xffffff} << 8 |
           static_cast<uint64_t>(depth) << 1 | uint64_t{with_returns};
}

bool em_parameter_borrows_proof(cc::Unit *c, uint32_t fn, uint32_t i, int depth,
                                bool *returns);
} // namespace

/* parameter i of fn holds an address only during the call; with returns, fn may also return a
   derived value, which *returns then tells */
static bool em_parameter_borrows(cc::Unit *c, uint32_t fn, uint32_t i,
                                 int depth, bool *returns)
{
    uint64_t key = em_borrow_answer_key(fn, i, depth, returns != nullptr);
    auto known = em_borrow_answers.find(key);
    if (known != em_borrow_answers.end()) {
        if (returns && known->second.returned)
            *returns = true;
        return known->second.borrows;
    }
    bool returned = false;
    bool *into = nullptr;
    if (returns)
        into = &returned;
    bool borrows = em_parameter_borrows_proof(c, fn, i, depth, into);
    em_borrow_answers.insert_or_assign(
        key, {.borrows = borrows, .returned = returned});
    if (returns && returned)
        *returns = true;
    return borrows;
}

namespace
{
bool em_parameter_borrows_proof(cc::Unit *c, uint32_t fn, uint32_t i, int depth,
                                bool *returns)
{
    const cc::Sym *y = &c->syms[fn];
    const cc::Node *body = nullptr;

    if (depth > EmBorrowDepthMax || y->kind != cc::AstSymbolKind::Function ||
        !(y->flags & cc::AstSymbolFlagDefined) || !y->body ||
        !em_borrow_definition_is_final(y) ||
        codegen_symbol_attributes(c, fn)->ifunc ||
        (ast_type(c, y->ty)->flags &
         (cc::AstTypeFlagVariadic | cc::AstTypeFlagNoPrototype)))
        return false;
    body = ast_node(c, y->body);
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
uint32_t em_argument_borrowed(cc::Unit *c, uint64_t serial, uint32_t fn,
                              uint32_t i, uint32_t arg)
{
    uint32_t n = arg;

    /* (another round's answers are of another AST) */
    if (em_borrow_answer_serial != serial) {
        em_borrow_answer_serial = serial;
        em_borrow_answers.clear();
    }

    while (ast_node(c, n)->op == cc::AstNodeKind::Cast &&
           (ast_node(c, n)->cast_kind() == cc::AstCastKind::Nop ||
            ast_node(c, n)->cast_kind() == cc::AstCastKind::PointerToPointer))
        n = ast_node(c, n)->a;
    if (ast_node(c, n)->op != cc::AstNodeKind::Address &&
        !(ast_node(c, n)->op == cc::AstNodeKind::Cast &&
          (ast_node(c, n)->cast_kind() == cc::AstCastKind::ArrayDecay ||
           ast_node(c, n)->cast_kind() == cc::AstCastKind::VectorAddress)))
        return 0;
    if (!em_parameter_borrows(c, fn, i, 0, nullptr))
        return 0;
    return n;
}
} // namespace codegen

} // extern "C++"
