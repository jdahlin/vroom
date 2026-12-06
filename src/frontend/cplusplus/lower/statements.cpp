/* statements.cpp: statements: blocks, declarations, selection, iteration, jumps (lower-internal.h) */
#include <array>
#include "lower-internal.h"

namespace cplusplus::lowering
{

/* ---- statements ----------------------------------------------------- */

uint32_t c_lowering::block(const uint32_t *items, uint32_t count)
{
    return cc::ast_builder_node(c, cc::AST_NODE_BLOCK, void_type, 0,
                                cc::ast_builder_list(c, items, count), count, 0,
                                0);
}

/* a case, default or identifier label */
static bool is_label(semantic_node::Kind k)
{
    return k == semantic_node::Kind::identifier_label ||
           k == semantic_node::Kind::case_label ||
           k == semantic_node::Kind::default_label;
}

/* labels, one or more, of a declaration-statement (of one declarator or
   several: `case 1: T a, b;` declares both in the block, [stmt.label]/1) */
bool c_lowering::labels_declaration(uint32_t item) const
{
    if (!is_label(node(item).kind))
        return false;
    while (is_label(node(item).kind))
        item = node(item).a;
    return node(item).kind == semantic_node::Kind::declaration_statement ||
           node(item).kind == semantic_node::Kind::declarations;
}

/* label item on an empty statement */
uint32_t c_lowering::empty_label(uint32_t item)
{
    const semantic_node &n = node(item);
    uint32_t empty = c_statement(c, 0);
    if (n.kind == semantic_node::Kind::case_label) {
        auto lo = static_cast<int64_t>(n.value);
        int64_t hi = lo;
        if (n.b)
            hi = static_cast<int64_t>(node(n.b).value);
        return cc::ast_builder_case_range(c, lo, hi, empty);
    }
    if (n.kind == semantic_node::Kind::default_label)
        return cc::ast_builder_node(c, cc::AST_NODE_DEFAULT, void_type, 0, 0,
                                    empty, 0, 0);
    return cc::ast_builder_label_define(
        c, label(static_cast<uint32_t>(n.value)), empty);
}

/* a block's statements; a declaration of several variables is one
   statement per variable, in the block's scope */
void c_lowering::block_items(uint32_t first, uint32_t count,
                             owned_array<uint32_t> &out)
{
    checked_span<const uint32_t> items = analysis.semantics.items(first);
    /* after a return, up to a statement that may hold a label */
    bool returned = false;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t item = items[i];
        /* a labeled declaration-statement declares in the block
           ([stmt.label]/1, [stmt.dcl]): the labels, then the declaration
           (in a block of its own the object would end with that block) */
        if (labels_declaration(item))
            while (is_label(node(item).kind)) {
                out.append(empty_label(item));
                item = node(item).a;
            }
        if (item != items[i])
            returned = false;
        const semantic_node &s = node(item);
        if (s.kind == semantic_node::Kind::declarations) {
            block_items(s.first, s.count, out);
            continue;
        }
        if (s.kind == semantic_node::Kind::return_statement)
            returned = true;
        else if (s.kind != semantic_node::Kind::declaration_statement &&
                 s.kind != semantic_node::Kind::expression_statement)
            returned = false;
        if (s.kind == semantic_node::Kind::declaration_statement) {
            if (returned && unreached_static(s))
                continue;
            declaration_items(s, out);
            continue;
        }
        out.append(statement(item));
    }
}

/* [stmt.dcl]/4: control never passes through this declaration, so a
   dynamically initialized static is defined with no guard and no
   initialization ([impl.clang] as clang's -O0) */
bool c_lowering::unreached_static(const semantic_node &n)
{
    const entity &x = analysis.entity_table[n.entity_a()];
    if (x.automatic || !n.b || constant_initializer(n.b))
        return false;
    uint32_t s = symbol(n.entity_a(), n.at);
    if (s) {
        cc::ast_builder_symbol_flags_add(c, s, cc::AST_SYMBOL_FLAG_DEFINED);
        cc::ast_builder_symbol_keep(c, s);
    }
    return true;
}

/* a variable declared in a block, and its constructor's call; one with a
   destructor is live until the block ends ([stmt.dcl]/2) */
void c_lowering::declaration_items(const semantic_node &n,
                                   owned_array<uint32_t> &out)
{
    /* the initializer is a full-expression ([intro.execution]/5.3): the
       temporaries of its arguments before the declaration, destroyed
       after it */
    located here(c, tokens.location(n.at));
    collection k = collect(true);
    owned_array<uint32_t> items, after;
    initialized_declaration(n, items);
    collected(k, out, after);
    for (uint32_t i : items)
        out.append(i);
    for (uint32_t a : after)
        out.append(a);
}

void c_lowering::initialized_declaration(const semantic_node &n,
                                         owned_array<uint32_t> &out)
{
    /* [ext:clang_vla] a typedef of a variably modified type: its bounds
       are evaluated here, as C's typedef has them */
    const entity &declared = analysis.entity_table[n.entity_a()];
    if (declared.kind == entity::Kind::typedef_name) {
        located here(c, tokens.location(n.at));
        uint32_t s = cc::ast_builder_symbol(c, cc::AST_SYMBOL_VARIABLE, "", 0,
                                            type(declared.type, n.at),
                                            cc::AST_STORAGE_TYPEDEF, 0, 1);
        out.append(c_declare(c, s));
        /* (a pointer to member is an offset or a function pair in C, which
           keeps no array type: the bounds of its member's are evaluated
           apart) */
        qualified_type t = declared.type;
        while (record(t).kind == type::Kind::pointer ||
               record(t).kind == type::Kind::array ||
               record(t).kind == type::Kind::lvalue_reference ||
               record(t).kind == type::Kind::rvalue_reference)
            t = record(t).operand;
        if (record(t).kind == type::Kind::pointer_to_member &&
            analysis.has_variable_bound(record(t).operand)) {
            cc::ast_qualified_type int_t =
                cc::ast_builder_type_basic(cc::AST_TYPE_INT);
            out.append(
                c_statement(c, cc::ast_builder_vla_bounds_evaluated(
                                   c, type(record(t).operand, n.at),
                                   cc::ast_builder_integer(c, int_t, 0))));
        }
        return;
    }
    entity_index outer_declaring = declaring;
    declaring = n.entity_a();
    initialized_variable(n, out);
    declaring = outer_declaring;
}

/* [class.copy.elision]/1.1 elides the copy of a return only: leaving the
   variable's scope otherwise destroys it ([stmt.jump]/2, [except.ctor]/1) */
void c_lowering::named_return_cleanup(entity_index e, token_index at,
                                      owned_array<uint32_t> &out)
{
    const entity &x = analysis.entity_table[e];
    qualified_type element;
    entity_index destructor = element_destructor(x.type, element);
    if (element_count(x.type, element))
        return;
    cc::ast_qualified_type vp = pointer_to(void_type), t = type(x.type, at);
    scope_record r;
    r.kind = scope_record::Kind::object;
    r.object_type = x.type;
    r.owner = e;
    r.in_result = true;
    r.guard = c_local(c, vp);
    if (cc::ast_builder_exceptions_enabled(c)) {
        uint32_t f = unwind_function(destructor, x.type, at);
        if (!f)
            return;
        cc::ast_builder_symbol_cleanup(c, r.guard, f);
    }
    out.append(c_declare(c, r.guard,
                         cast(address_of(result_node(t), pointer_to(t)), vp,
                              cc::AST_CAST_POINTER_TO_POINTER)));
    live.append(r);
}

void c_lowering::initialized_variable(const semantic_node &n,
                                      owned_array<uint32_t> &out)
{
    entity_index e = n.entity_a();
    const entity &x = analysis.entity_table[e];
    qualified_type object;
    entity_index destructor = element_destructor(x.type, object);
    if (n.b && x.automatic &&
        node(n.b).kind == semantic_node::Kind::bind_reference) {
        /* [class.temporary]/6: "The temporary object to which the
           reference is bound ... persists for the lifetime of the
           reference" (through the base subobjects it names) */
        extended_temporary = bound_temporary(n.b);
    }
    extended_members.clear();
    if (n.b && x.automatic)
        extend_members(n.b);
    if (n.b && x.automatic) {
        /* [dcl.init.list]/6: the backing array lives as long as the
           initializer_list object */
        uint32_t list = n.b;
        if (node(list).kind == semantic_node::Kind::bind_reference)
            list = node(list).a;
        if (const semantic_node *array = backing_array(list))
            extended_temporary = array;
    }
    if (!x.automatic && (destructor || (n.b && !constant_initializer(n.b)))) {
        /* [stmt.dcl]/4: initialized the first time control passes
           through, under a guard */
        guarded_initialization(n, destructor, out);
        return;
    }
    if (e == named_return && named_return) {
        /* [class.copy.elision]/1.1: the variable is the result object */
        if (n.b) {
            cc::ast_qualified_type t = type(x.type, n.at);
            uint32_t at = c_local(c, pointer_to(t));
            uint32_t made = initialize_into(at, x.type, t, n.b, true);
            if (!made)
                return;
            out.append(
                c_declare(c, at, address_of(result_node(t), pointer_to(t))));
            out.append(c_statement(c, made));
        }
    } else if (!n.b ||
               (node(n.b).kind != semantic_node::Kind::construct &&
                !(node(n.b).kind == semantic_node::Kind::initializer_list &&
                  piecewise_initializer(n.b)) &&
                !built_in_place(x.type)) ||
               !x.automatic) {
        /* a block's object, whose destructor is called below */
        out.append(declaration(n));
    } else {
        uint32_t s = symbol(e, n.at);
        uint32_t made = initialization(e, n.b, n.at);
        if (!made)
            return;
        out.append(c_declare(c, s));
        out.append(c_statement(c, made));
    }
    if (destructor && e == named_return && named_return)
        named_return_cleanup(e, n.at, out);
    if (destructor && e != named_return) {
        scope_record r;
        r.kind = scope_record::Kind::object;
        r.symbol = symbol(e, n.at);
        r.object_type = x.type;
        r.owner = e;
        if (x.automatic)
            r.guard = guard_object(r.symbol, x.type, destructor, n.at, out);
        live.append(r);
    }
}

/* a block: its statements, then the destructor calls of the objects it
   declared ([stmt.dcl]/2); prefix (if any) first */
uint32_t c_lowering::scoped_block(const semantic_node &n, uint32_t prefix)
{
    size_t mark = live.size();
    owned_array<uint32_t> items;
    if (prefix)
        items.append(prefix);
    block_items(n.first, n.count, items);
    destroy(mark, items, n.at);
    live.resize(mark);
    return block(items);
}

/* the substatement of an iteration or switch statement, which a break (and
   for a loop, a continue) leaves */
uint32_t c_lowering::loop_body(uint32_t n, bool is_switch)
{
    size_t mark = live.size();
    scope_record r;
    r.kind = scope_record::Kind::loop;
    if (is_switch)
        r.kind = scope_record::Kind::switch_;
    live.append(r);
    uint32_t s = statement(n);
    live.resize(mark);
    return s;
}

/*
 * [stmt.while]/2, [stmt.for]/1: while (condition) statement, with the step
 * after the statement (a for statement's expression, 0 if none):
 *     for (;;) { condition's declaration; if (condition) { statement }
 *                else { destroy the declaration's objects; break; }
 *                continue_label: step; destroy them; }
 * so that the condition's variable lives through the statement and the
 * step and is destroyed before the next test; without one, C's own loop.
 * A condition's temporaries are those of its full-expression.
 */
uint32_t c_lowering::loop(uint32_t cond_node, uint32_t step_node,
                          uint32_t body_node, token_index at)
{
    bool declares = cond_node && node(cond_node).kind ==
                                     semantic_node::Kind::condition_declaration;
    if (!declares) {
        uint32_t cond = 0, step = 0;
        if (cond_node) {
            cond = condition(cond_node, no_statements, false);
            if (!cond)
                return 0;
        }
        if (step_node) {
            step = full_value(step_node, true);
            if (!step)
                return 0;
        }
        uint32_t body = loop_body(body_node, false);
        if (!step_node && cond)
            return cc::ast_builder_node(c, cc::AST_NODE_WHILE, void_type, cond,
                                        body, 0, 0, 0);
        std::array<uint32_t, 2> step_body = {step, body};
        return cc::ast_builder_node(
            c, cc::AST_NODE_FOR, void_type, 0, cond,
            cc::ast_builder_list(c, step_body.data(), 2), 0, 0);
    }
    size_t mark = live.size();
    scope_record r;
    r.kind = scope_record::Kind::loop;
    live.append(r);
    owned_array<uint32_t> items;
    uint32_t cond = condition(cond_node, items);
    if (!cond)
        return 0;
    if (step_node) {
        live[mark].continue_label = cc::ast_builder_label(c, "", 0);
        live[mark].continue_mark = live.size();
    }
    uint32_t body = statement(body_node);
    owned_array<uint32_t> leave;
    destroy(mark + 1, leave, at);
    leave.append(
        cc::ast_builder_node(c, cc::AST_NODE_BREAK, void_type, 0, 0, 0, 0, 0));
    items.append(if_statement(cond, body, block(leave)));
    if (step_node) {
        uint32_t step = full_value(step_node, true);
        if (!step)
            return 0;
        items.append(cc::ast_builder_label_define(c, live[mark].continue_label,
                                                  c_statement(c, step)));
    }
    destroy(mark + 1, items, at);
    live.resize(mark);
    std::array<uint32_t, 2> step_body = {0, block(items)};
    return cc::ast_builder_node(c, cc::AST_NODE_FOR, void_type, 0, 0,
                                cc::ast_builder_list(c, step_body.data(), 2), 0,
                                0);
}

/* whether the glvalue n designates an object or function of static
   storage duration ([basic.stc.static]) at an address known before the
   program runs: a variable's, a function, a string literal, or a part of
   one at a constant place */
/* the glvalue a constexpr reference variable e is bound to, when it is an
   object of static storage duration (an address the linker resolves); 0
   otherwise */
uint32_t c_lowering::constant_reference_referent(entity_index e) const
{
    const entity &x = analysis.entity_table[e];
    if (x.kind != entity::Kind::variable || !is_reference(x.type) ||
        !x.definition)
        return 0;
    /* [basic.start.static]/3: a reference of static storage duration, bound
       to an object of static storage duration, is read as that object by
       another static initializer, as clang folds it (a reference is never
       rebound); the bound object is checked below */
    if ((!x.constexpr_ || x.usable != constness::constant) &&
        (x.automatic || x.c11_thread_local || x.nonstatic_member))
        return 0;
    const semantic_node &d = node(x.definition);
    if (d.kind != semantic_node::Kind::bind_reference || !d.a ||
        !is_glvalue(node(d.a)) || !static_lvalue(d.a))
        return 0;
    return d.a;
}

bool c_lowering::static_lvalue(uint32_t n) const
{
    const semantic_node &x = node(n);
    switch (x.kind) {
    case semantic_node::Kind::string_literal:
        return true;
    case semantic_node::Kind::entity: {
        const entity &e = analysis.entity_table[x.entity_a()];
        if (is_reference(e.type))
            return constant_reference_referent(x.entity_a()) != 0 ||
                   (e.kind == entity::Kind::variable && !e.automatic &&
                    !e.c11_thread_local && !e.nonstatic_member &&
                    e.definition && constant_extended_temporary(e.definition));
        /* (a thread's object has no address the linker resolves) */
        return e.kind == entity::Kind::function ||
               (e.kind == entity::Kind::variable && !e.automatic &&
                !e.nonstatic_member && !e.c11_thread_local);
    }
    case semantic_node::Kind::member:
        return static_lvalue(x.a);
    /* [ext:gnu_complex] __real and __imag of a glvalue: a part of it */
    case semantic_node::Kind::complex_part:
        return is_glvalue(node(x.a)) && static_lvalue(x.a);
    case semantic_node::Kind::subscript:
        return address_constant(x.a) && constant_offset(x.b);
    case semantic_node::Kind::indirection:
        return address_constant(x.a);
    /* [expr.cond]/4: a glvalue conditional whose condition is a constant
       designates one operand, known statically when both are */
    case semantic_node::Kind::conditional:
        return node(x.a).evaluation == constness::constant &&
               static_lvalue(x.b) && static_lvalue(x.c);
    default:
        return false;
    }
}

/* the integer an address constant adds to an address ([expr.const]/11):
   a literal, or an expression constant_initializer folds (a const
   variable's read, its conversions and arithmetic) */
bool c_lowering::constant_offset(uint32_t n) const
{
    const semantic_node &x = node(n);
    if (x.kind == semantic_node::Kind::constant)
        return true;
    return !address_constant(n) && constant_initializer(n);
}

/* [expr.const]/11: "a prvalue core constant expression of pointer type ...
   contains the address of an object with static storage duration, ... the
   address of a non-immediate function, or a null pointer value": an
   address the linker resolves */
bool c_lowering::address_constant(uint32_t n) const
{
    const semantic_node &x = node(n);
    switch (x.kind) {
    case semantic_node::Kind::label_address:
        /* the linker resolves it ([ext:gnu_labels_as_values]) */
        return true;
    case semantic_node::Kind::address:
        return static_lvalue(x.a);
    case semantic_node::Kind::conversion:
        switch (static_cast<conversion_kind>(x.op)) {
        case conversion_kind::array_to_pointer:
        case conversion_kind::function_to_pointer:
            return static_lvalue(x.a);
        case conversion_kind::lvalue_to_rvalue:
            if (node(x.a).kind == semantic_node::Kind::entity) {
                const entity &e = analysis.entity_table[node(x.a).entity_a()];
                if (e.kind == entity::Kind::variable && e.constexpr_ &&
                    e.definition && address_constant(e.definition))
                    return true;
            }
            return false;
        case conversion_kind::pointer:
        case conversion_kind::qualification_cast:
        case conversion_kind::pointer_cast:
            return address_constant(x.a);
        case conversion_kind::derived_to_base:
            /* a virtual base's offset is read from the virtual table */
            return !analysis.entity_table[x.entity_b()].virtual_base &&
                   address_constant(x.a);
        default:
            return false;
        }
    case semantic_node::Kind::binary: {
        /* E1 + E2, E1 - E2 of a pointer and a constant integer */
        if (record(x.type).kind != type::Kind::pointer)
            return false;
        const semantic_node &a = node(x.a);
        if (record(a.type).kind == type::Kind::pointer)
            return address_constant(x.a) && constant_offset(x.b);
        return address_constant(x.b) && constant_offset(x.a);
    }
    default:
        return false;
    }
}

/* the address of a variable of static storage duration (or a member of
   one) or of a function, none of them weak: never a null pointer, and
   evaluating it has no effect */
bool c_lowering::nonnull_address(uint32_t n) const
{
    const semantic_node &x = node(n);
    uint32_t object = 0;
    if (x.kind == semantic_node::Kind::address)
        object = x.a;
    else if (x.kind == semantic_node::Kind::conversion) {
        switch (static_cast<conversion_kind>(x.op)) {
        case conversion_kind::array_to_pointer:
        case conversion_kind::function_to_pointer:
            object = x.a;
            break;
        case conversion_kind::pointer:
        case conversion_kind::qualification_cast:
            return nonnull_address(x.a);
        default:
            return false;
        }
    } else {
        return false;
    }
    while (node(object).kind == semantic_node::Kind::member)
        object = node(object).a;
    const semantic_node &o = node(object);
    if (o.kind != semantic_node::Kind::entity)
        return false;
    const entity &e = analysis.entity_table[o.entity_a()];
    if (is_reference(e.type) || e.gnu_flags.has(GnuFlag::weak))
        return false;
    return e.kind == entity::Kind::function ||
           (e.kind == entity::Kind::variable && !e.automatic &&
            !e.nonstatic_member);
}

/* a null pointer constant converted to a pointer ([conv.ptr]/1) */
bool c_lowering::null_pointer(uint32_t n) const
{
    const semantic_node &x = node(n);
    return x.kind == semantic_node::Kind::conversion &&
           static_cast<conversion_kind>(x.op) ==
               conversion_kind::null_pointer &&
           node(x.a).evaluation == constness::constant;
}

/* whether evaluating n reads or does something only the running program
   has: a call, a constructor, an assignment, a variable's value.  An
   initializer without any that analysis could not fold (clang folds an
   out-of-range shift, say) is not lowered as dynamic initialization */
bool c_lowering::needs_run_time(uint32_t n) const
{
    if (!n)
        return false;
    const semantic_node &x = node(n);
    switch (x.kind) {
    case semantic_node::Kind::call:
    case semantic_node::Kind::construct:
    case semantic_node::Kind::assignment:
    case semantic_node::Kind::increment:
        return true;
    case semantic_node::Kind::bind_reference:
        /* [class.temporary]/6: a temporary of static storage, made and
           its destructor registered when the program starts */
        if (!is_glvalue(node(x.a)))
            return true;
        /* [basic.start.dynamic]: a reference variable whose object is not
           known statically (it is bound by a call) is read when the
           initialization runs */
        if (node(x.a).kind == semantic_node::Kind::entity &&
            is_reference(analysis.entity_table[node(x.a).entity_a()].type) &&
            !static_lvalue(x.a))
            return true;
        break;
    case semantic_node::Kind::conversion:
        if (static_cast<conversion_kind>(x.op) ==
                conversion_kind::lvalue_to_rvalue &&
            !constant_initializer(n))
            return true;
        break;
    default:
        break;
    }
    if (x.kind == semantic_node::Kind::address ||
        x.kind == semantic_node::Kind::bind_reference) {
        /* [basic.stc.thread]: a thread's object (or a member of it) has its
           address at run time */
        uint32_t object = x.a;
        while (node(object).kind == semantic_node::Kind::member)
            object = node(object).a;
        if (node(object).kind == semantic_node::Kind::entity &&
            analysis.entity_table[node(object).entity_a()].c11_thread_local)
            return true;
    }
    if (x.kind == semantic_node::Kind::entity ||
        x.kind == semantic_node::Kind::member ||
        x.kind == semantic_node::Kind::member_pointer)
        return false;
    if (needs_run_time(x.a) || needs_run_time(x.b) || needs_run_time(x.c) ||
        needs_run_time(x.d))
        return true;
    checked_span<const uint32_t> items = analysis.semantics.items(x.first);
    for (uint32_t i = 0; i < x.count; i++)
        if (needs_run_time(items[i]))
            return true;
    return false;
}

/* whether an initializer is a constant C emits as data */
/* [expr.const]/11: arithmetic of a 128-bit integer type on constants
   whose value the analysis evaluated but does not keep in its 64 bits
   (libc++'s __pow10_128: __uint128_t(10000000000000000000) * 10): the
   initializer as written, which C folds as a constant expression too */
bool c_lowering::wide_constant_arithmetic(uint32_t n) const
{
    const semantic_node &x = node(n);
    if (x.kind == semantic_node::Kind::constant)
        return true;
    const struct type &t = record(x.type);
    if (t.kind != type::Kind::fundamental ||
        (t.fundamental != fundamental_type::int128 &&
         t.fundamental != fundamental_type::unsigned_int128) ||
        x.evaluation == constness::not_constant)
        return false;
    if (x.kind == semantic_node::Kind::conversion)
        return static_cast<conversion_kind>(x.op) ==
                   conversion_kind::integral &&
               (node(x.a).kind == semantic_node::Kind::constant ||
                wide_constant_arithmetic(x.a));
    if (x.kind == semantic_node::Kind::unary)
        return wide_constant_arithmetic(x.a);
    if (x.kind == semantic_node::Kind::binary)
        return wide_constant_arithmetic(x.a) && wide_constant_arithmetic(x.b);
    return false;
}

bool c_lowering::constant_initializer(uint32_t n) const
{
    const semantic_node &x = node(n);
    if (wide_constant_arithmetic(n))
        return true;
    switch (x.kind) {
    case semantic_node::Kind::constant:
    case semantic_node::Kind::zero:
    case semantic_node::Kind::string_literal:
        return true;
    case semantic_node::Kind::initializer_list: {
        checked_span<const uint32_t> items = analysis.semantics.items(x.first);
        for (uint32_t i = 0; i < x.count; i++)
            if (!constant_initializer(items[i]))
                return false;
        return true;
    }
    case semantic_node::Kind::member_pointer:
    /* [ext:clang_source_location] a number, or the address of data of
       its own (source_location) */
    case semantic_node::Kind::source_location:
        return true;
    case semantic_node::Kind::conversion: {
        if (address_constant(n))
            return true;
        entity_index member = 0;
        int64_t adjustment = 0;
        if (member_pointer_value(n, member, adjustment))
            return true;
        /* integer-to-pointer cast of a constant integer (e.g.
           reinterpret_cast<T*>(1)) or pointer-to-integer cast of an address
           constant (e.g. reinterpret_cast<uintptr_t>(&fn)) is emitted as
           constant data */
        if (record(x.type).kind == type::Kind::pointer && x.a &&
            node(x.a).evaluation == constness::constant &&
            record(node(x.a).type).kind == type::Kind::fundamental)
            return true;
        if (record(x.type).kind == type::Kind::fundamental && x.a &&
            address_constant(x.a))
            return true;
        /* a pointer converted to another pointer type ([conv.qual]) is
           constant data when what it converts is (a constant integer
           cast to a pointer, then to const) */
        if (record(x.type).kind == type::Kind::pointer && x.a &&
            record(node(x.a).type).kind == type::Kind::pointer &&
            (static_cast<conversion_kind>(x.op) == conversion_kind::pointer ||
             static_cast<conversion_kind>(x.op) ==
                 conversion_kind::qualification_cast ||
             static_cast<conversion_kind>(x.op) ==
                 conversion_kind::pointer_cast) &&
            constant_initializer(x.a))
            return true;
        /* a read of a variable is code, unless read() folds it */
        return x.evaluation == constness::constant &&
               (static_cast<conversion_kind>(x.op) !=
                    conversion_kind::lvalue_to_rvalue ||
                folded_read(node(x.a)));
    }
    case semantic_node::Kind::bind_reference:
        /* a reference bound to an object of static storage duration */
        return static_lvalue(x.a);
    default:
        return x.evaluation == constness::constant || address_constant(n);
    }
}

/* a variable declared in a block: an automatic one is a C declaration, a
   static one's symbol holds its initializer */
uint32_t c_lowering::declaration(const semantic_node &n)
{
    entity_index e = n.entity_a();
    const entity &x = analysis.entity_table[e];
    uint32_t s = symbol(e, n.at);
    if (!s)
        return 0;
    uint32_t init = 0;
    if (!x.automatic && !n.b && holds_data_member_pointer(x.type)) {
        if (record(x.type).kind != type::Kind::pointer_to_member)
            return fail("a pointer to data member zero-initialized as part "
                        "of an object",
                        n.at);
        init = null_member_pointer(x.type, n.at);
    }
    if (n.b) {
        if (!x.automatic && !constant_initializer(n.b))
            return fail("a static local with dynamic initialization", n.at);
        init = initializer(n.b);
        if (!init)
            return 0;
    }
    if (!x.automatic) {
        cc::ast_builder_symbol_flags_add(c, s, cc::AST_SYMBOL_FLAG_DEFINED);
        /* [impl.clang]: a static local is emitted with its function,
           referred to or not; an inline function's where the function is
           (its declaration in the body) */
        cc::ast_builder_symbol_body(c, s, init);
        if (analysis.entity_table[enclosing_function(e)].inline_) {
            cc::ast_builder_symbol_with_function(c, s);
            return c_declare(c, s);
        }
        cc::ast_builder_symbol_keep(c, s);
        return c_statement(c, 0);
    }
    return c_declare(c, s, init);
}

/* [stmt.pre]/4: a condition that declares is that declaration (its
   initializer a full-expression, its variable live in the statement),
   then the variable's value as the condition */
uint32_t c_lowering::condition(uint32_t n, owned_array<uint32_t> &out,
                               bool in_block)
{
    const semantic_node &x = node(n);
    if (x.kind == semantic_node::Kind::condition_declaration) {
        declaration_items(node(x.a), out);
        n = x.b;
    }
    if (!in_block) {
        uint32_t whole = full_value(n, false);
        if (!whole)
            return 0;
        return truth(whole);
    }
    /* (in out's block, where the temporaries' unwinding guards go
       ([except.ctor]/1): the value held, then the temporaries destroyed) */
    owned_array<uint32_t> after;
    uint32_t value = full_expression(n, false, out, after, true);
    if (!value)
        return 0;
    if (!after.empty()) {
        cc::ast_qualified_type held_type = ast_unqualified_type(type_of(value));
        uint32_t held = c_local(c, held_type);
        out.append(c_declare(c, held, value));
        for (uint32_t a : after)
            out.append(a);
        value = c_variable(c, held, held_type);
    }
    return truth(value);
}

/* [impl.clang]: whether the statement s has a label in it (CodeGen's
   ContainsLabel), which a jump may reach: a case or default label too,
   unless it belongs to a switch inside s (ignore_cases) */
bool c_lowering::contains_label(uint32_t s, bool ignore_cases) const
{
    if (!s || s >= analysis.semantics.size())
        return false;
    const semantic_node &n = node(s);
    if (n.kind < semantic_node::Kind::block ||
        n.kind > semantic_node::Kind::null_statement)
        return false;
    switch (n.kind) {
    case semantic_node::Kind::identifier_label:
        return true;
    case semantic_node::Kind::case_label:
    case semantic_node::Kind::default_label:
        if (!ignore_cases)
            return true;
        break;
    case semantic_node::Kind::switch_statement:
        ignore_cases = true;
        break;
    case semantic_node::Kind::block:
    case semantic_node::Kind::declarations: {
        checked_span<const uint32_t> items = analysis.semantics.items(n.first);
        for (uint32_t i = 0; i < n.count; i++)
            if (contains_label(items[i], ignore_cases))
                return true;
        return false;
    }
    case semantic_node::Kind::declaration_statement:
        return false;
    default:
        break;
    }
    return contains_label(n.a, ignore_cases) ||
           contains_label(n.b, ignore_cases) ||
           contains_label(n.c, ignore_cases) ||
           contains_label(n.d, ignore_cases);
}

/* [stmt.if]/3, [stmt.switch]/7, [stmt.for]/1: an init-statement before
   the statement, its variables in the statement's scope */
void c_lowering::init_statement(uint32_t n, owned_array<uint32_t> &out)
{
    if (!n)
        return;
    const semantic_node &first = node(n);
    if (first.kind == semantic_node::Kind::declarations)
        block_items(first.first, first.count, out);
    else if (first.kind == semantic_node::Kind::declaration_statement)
        declaration_items(first, out);
    else if (first.kind != semantic_node::Kind::null_statement)
        out.append(statement(n));
}

/* the automatic variables in scope at each label of the function, for a
   goto's [stmt.dcl]/2: a block's declarations before the label and those
   of the statements around it (an init-statement's, a condition's) */
void c_lowering::label_scopes(uint32_t s, owned_array<uint32_t> &path)
{
    if (!s || s >= analysis.semantics.size())
        return;
    const semantic_node &n = node(s);
    if (n.kind == semantic_node::Kind::condition_declaration) {
        label_scopes(n.a, path);
        return;
    }
    if (n.kind < semantic_node::Kind::block ||
        n.kind > semantic_node::Kind::null_statement)
        return;
    switch (n.kind) {
    case semantic_node::Kind::declarations: {
        checked_span<const uint32_t> items = analysis.semantics.items(n.first);
        for (uint32_t i = 0; i < n.count; i++)
            label_scopes(items[i], path);
        return;
    }
    case semantic_node::Kind::declaration_statement:
        path.append(n.a);
        return;
    case semantic_node::Kind::identifier_label:
        label_paths.append(static_cast<uint32_t>(n.value));
        label_paths.append(static_cast<uint32_t>(path.size()));
        for (uint32_t e : path)
            label_paths.append(e);
        label_scopes(n.a, path);
        return;
    default:
        break;
    }
    size_t mark = path.size();
    if (n.kind == semantic_node::Kind::block) {
        checked_span<const uint32_t> items = analysis.semantics.items(n.first);
        for (uint32_t i = 0; i < n.count; i++)
            label_scopes(items[i], path);
    } else {
        /* an if or switch's init-statement is d, before its condition a */
        label_scopes(n.d, path);
        label_scopes(n.a, path);
        label_scopes(n.b, path);
        label_scopes(n.c, path);
    }
    path.resize(mark);
}

bool c_lowering::in_label_scope(uint32_t identifier, entity_index e) const
{
    for (size_t i = 0; i + 1 < label_paths.size();) {
        uint32_t count = label_paths[i + 1];
        if (label_paths[i] == identifier) {
            for (uint32_t k = 0; k < count; k++)
                if (entity_index_in(label_paths[i + 2 + k]) == e)
                    return true;
            return false;
        }
        i += 2 + count;
    }
    return false;
}

uint32_t c_lowering::label(uint32_t identifier)
{
    for (const label_record &l : labels)
        if (l.identifier == identifier)
            return l.label;
    size_t length = 0;
    const char *s = tokens.pp.identifier_spelling(identifier - 1, &length);
    label_record made;
    made.identifier = identifier;
    made.label = cc::ast_builder_label(c, s, length);
    labels.append(made);
    return made.label;
}

/*
 * [ext:gnu_asm_statements] asm (...) as C's AST_NODE_ASM: the template,
 * the constraints and the clobbers as the strings they spell, an output
 * as the lvalue it designates, an input read (a variable usable in a
 * constant expression as its value, as `read` gives it).  The temporaries
 * of the operands are the statement's own, destroyed after it.  What the
 * C front end's asm record has no room for is refused: asm goto, and an
 * operand that is not a scalar (a class or union object, which C's code
 * generator cannot put in a register).
 */
uint32_t c_lowering::asm_statement(const semantic_node &n)
{
    if (n.value & 4)
        return fail("an asm goto statement (labels as asm operands)", n.at);
    checked_span<const uint32_t> items = analysis.semantics.items(n.first);
    checked_span<const uint32_t> clobbers = analysis.semantics.items(n.b);
    /* the strings, in one buffer: the template, then each operand's name
       and constraint, then the clobbers */
    owned_buffer pool;
    owned_array<size_t> ends; /* where each string ends, from 0 */
    ends.append(0);
    auto written = [&](token_index t, bool characters) {
        if (characters)
            gnu_asm_string_value(tokens, t, pool);
        else if (t)
            tokens.spelling(t, pool.get());
        ends.append(pool.size());
    };
    written(n.at, true);
    for (uint32_t i = 0; i < n.count; i++) {
        const semantic_node &o = node(items[i]);
        written(static_cast<token_index>(o.b), false);
        written(o.at, true);
        const struct type &t = record(o.type);
        /* ([ext:gnu_asm_statements] a class or vector operand, as C's: in a register
           when its size is one, memory otherwise, the code generator's
           rules; hwy::float16_t in PreventElision's "+r") */
        if (t.kind != type::Kind::fundamental &&
            t.kind != type::Kind::pointer &&
            t.kind != type::Kind::enumeration &&
            t.kind != type::Kind::class_type && !is_vector_kind(t.kind))
            return fail("an asm operand that is not of a scalar, class or "
                        "vector type",
                        o.at);
    }
    for (uint32_t i = 0; i < n.c; i++)
        written(token_index{clobbers[i]}, true);
    auto text = [&](size_t index) {
        cc::ast_builder_asm_text t;
        t.text = pool.data() + ends[index];
        t.length = ends[index + 1] - ends[index];
        return t;
    };
    collection k = collect();
    owned_array<cc::ast_builder_asm_operand> operands;
    for (uint32_t i = 0; i < n.count; i++) {
        const semantic_node &o = node(items[i]);
        cc::ast_builder_asm_operand made;
        made.name = text(1 + 2 * i);
        if (!o.b)
            made.name.text = nullptr;
        made.constraint = text(2 + 2 * i);
        /* an output is the object itself, an input the value read (an
           lvalue stays one for the code generator to give in memory) */
        if (o.value)
            made.expr = object(o.a);
        else
            made.expr = read(o.a);
        if (!made.expr)
            return 0;
        operands.append(made);
    }
    owned_array<cc::ast_builder_asm_text> clobber_text;
    for (uint32_t i = 0; i < n.c; i++)
        clobber_text.append(text(1 + 2 * n.count + i));
    uint32_t made = cc::ast_builder_asm(c, text(0), n.value & 1, n.value & 2,
                                        n.value & 8, operands.data(), n.a,
                                        n.count, clobber_text.data(), n.c);
    owned_array<uint32_t> before, after;
    collected(k, before, after);
    if (before.empty() && after.empty())
        return made;
    before.append(made);
    for (uint32_t a : after)
        before.append(a);
    return block(before);
}

/* { long i; for (i = 0; i < count; i++) body } (or last first), body's
   array_index the variable i */
uint32_t c_lowering::array_loop(const semantic_node &n)
{
    cc::ast_qualified_type index_type =
        cc::ast_builder_type_basic(cc::AST_TYPE_LONG);
    uint32_t i = c_local(c, index_type);
    uint32_t enclosing = array_index_symbol;
    array_index_symbol = i;
    partial_array elements = member_array;
    member_array = partial_array();
    uint32_t built = 0;
    if (elements.guard) {
        /* the elements before this one are built */
        const semantic_node &each = node(node(n.a).a);
        uint32_t lvalue = expression(each.a);
        if (!lvalue)
            return 0;
        cc::ast_qualified_type pointer = pointer_to(type(each.type, each.at));
        uint32_t first =
            make(cc::AST_NODE_BINARY, pointer, address_of(lvalue, pointer),
                 to_ptrdiff(c_variable(c, i, index_type)), 0,
                 lex::LEX_TOKEN_MINUS, 0);
        built = c_statement(c, partial_array_set(elements, first,
                                                 c_variable(c, i, index_type)));
    }
    uint32_t body = statement(n.a);
    if (built && body) {
        std::array<uint32_t, 2> both = {built, body};
        body = block(both.data(), 2);
    }
    array_index_symbol = enclosing;
    if (!body)
        return 0;
    std::array<uint32_t, 2> items = {
        c_declare(c, i),
        counted_loop(i, index_type,
                     cc::ast_builder_integer(c, index_type,
                                             static_cast<int64_t>(n.value)),
                     n.b, body)};
    return block(items.data(), 2);
}

uint32_t c_lowering::statement(uint32_t index)
{
    if (failure.what || !index)
        return 0;
    const semantic_node &n = node(index);
    located here(c, tokens.location(n.at));
    switch (n.kind) {
    case semantic_node::Kind::block:
    case semantic_node::Kind::declarations:
        return scoped_block(n, 0);
    case semantic_node::Kind::expression_statement: {
        if ((n.d == semantic_analysis::complete_object_only &&
             structor_variant == 2) ||
            (n.d != semantic_analysis::complete_object_only &&
             structor_variant == 3))
            /* [class.base.init]/7: a virtual base is initialized by the
               most derived class's constructor alone (and destroyed by its
               destructor, which runs the rest as the base object one,
               variant 3) */
            return c_statement(c, 0);
        owned_array<uint32_t> items, after;
        materialize_discarded = n.c != 0;
        uint32_t e = full_expression(n.a, true, items, after, true);
        materialize_discarded = false;
        if (!e)
            return 0;
        if (items.empty() && after.empty())
            return c_statement(c, e);
        items.append(c_statement(c, e));
        for (uint32_t a : after)
            items.append(a);
        return block(items);
    }
    case semantic_node::Kind::assume_statement:
    case semantic_node::Kind::null_statement:
        return c_statement(c, 0);
    case semantic_node::Kind::array_loop:
        return array_loop(n);
    case semantic_node::Kind::try_statement:
        return try_statement(n);
    case semantic_node::Kind::gnu_asm_statement:
        return asm_statement(n);
    case semantic_node::Kind::declaration_statement: {
        /* a substatement that is a declaration: [stmt.pre]/2 its own block
           scope */
        size_t mark = live.size();
        owned_array<uint32_t> items;
        declaration_items(n, items);
        destroy(mark, items, n.at);
        live.resize(mark);
        return block(items);
    }
    case semantic_node::Kind::if_statement:
    case semantic_node::Kind::switch_statement: {
        /* if consteval: at run time only the other substatement */
        if (n.kind == semantic_node::Kind::if_statement && n.op == 2) {
            if (n.c)
                return statement(n.c);
            return c_statement(c, 0);
        }
        /* [stmt.if]/3, [stmt.switch]/7: an init-statement is the statement
           before the if or switch, in a block around both; a condition
           that declares likewise ([stmt.select]: its scope is the
           statement), its variables destroyed after it */
        size_t mark = live.size();
        owned_array<uint32_t> items;
        init_statement(n.d, items);
        /* [impl.clang]: a switch's constant condition (c) stands for the
           condition's evaluation; a declaration in it is still made */
        uint32_t selector = n.a;
        if (n.kind == semantic_node::Kind::switch_statement && n.c) {
            selector = n.c;
            const semantic_node &declares = node(n.a);
            if (declares.kind == semantic_node::Kind::condition_declaration)
                declaration_items(node(declares.a), items);
        }
        uint32_t cond = condition(selector, items);
        if (!cond)
            return 0;
        uint32_t made = 0;
        /* [impl.clang]: the substatement a constant condition selects
           (the condition has no effect: its value is a constant) */
        uint32_t taken = n.b, dead = n.c;
        if (!n.value) {
            taken = n.c;
            dead = n.b;
        }
        if (n.kind == semantic_node::Kind::if_statement && n.op == 1 &&
            !contains_label(dead, false)) {
            made = c_statement(c, 0);
            if (taken)
                made = statement(taken);
        } else if (n.kind == semantic_node::Kind::if_statement)
            made = if_statement(cond, statement(n.b), statement(n.c));
        else
            made = cc::ast_builder_node(c, cc::AST_NODE_SWITCH, void_type, cond,
                                        loop_body(n.b, true), 0, 0, 0);
        if (items.empty() && live.size() == mark)
            return made;
        items.append(made);
        destroy(mark, items, n.at);
        live.resize(mark);
        return block(items);
    }
    case semantic_node::Kind::while_statement:
        return loop(n.a, 0, n.b, n.at);
    case semantic_node::Kind::do_statement: {
        uint32_t body = loop_body(n.a, false);
        uint32_t cond = full_value(n.b, false);
        if (!cond)
            return 0;
        return cc::ast_builder_node(c, cc::AST_NODE_DO, void_type, truth(cond),
                                    body, 0, 0, 0);
    }
    case semantic_node::Kind::for_statement: {
        /* [stmt.for]/1: { init-statement while (condition) { statement
           expression ; } } */
        size_t mark = live.size();
        owned_array<uint32_t> items;
        init_statement(n.a, items);
        uint32_t made = loop(n.b, n.c, n.d, n.at);
        if (items.empty() && live.size() == mark)
            return made;
        items.append(made);
        destroy(mark, items, n.at);
        live.resize(mark);
        return block(items);
    }
    case semantic_node::Kind::case_label: {
        auto lo = static_cast<int64_t>(n.value);
        int64_t hi = lo;
        if (n.b)
            hi = static_cast<int64_t>(node(n.b).value);
        return cc::ast_builder_case_range(c, lo, hi, statement(n.a));
    }
    case semantic_node::Kind::default_label:
        return cc::ast_builder_node(c, cc::AST_NODE_DEFAULT, void_type, 0, 0,
                                    statement(n.a), 0, 0);
    case semantic_node::Kind::identifier_label: {
        uint32_t l = label(static_cast<uint32_t>(n.value));
        return cc::ast_builder_label_define(c, l, statement(n.a));
    }
    case semantic_node::Kind::goto_statement: {
        /* [stmt.dcl]/2: the objects live here and not at the label are
           destroyed, last constructed first; those the label has in scope
           are the first ones live (a jump into an object's scope past its
           declaration is ill-formed, [stmt.dcl]/3) */
        auto identifier = static_cast<uint32_t>(n.value);
        uint32_t jump = cc::ast_builder_node(c, cc::AST_NODE_GOTO, void_type,
                                             label(identifier), 0, 0, 0, 0);
        if (!leaving_objects())
            return jump;
        if (!label_paths_made) {
            owned_array<uint32_t> path;
            label_scopes(function_root, path);
            label_paths_made = true;
        }
        size_t from = live.size();
        for (size_t i = 0; i < live.size(); i++)
            if (live[i].kind == scope_record::Kind::object &&
                !in_label_scope(identifier, live[i].owner)) {
                from = i;
                break;
            }
        if (from == live.size())
            return jump;
        owned_array<uint32_t> items;
        destroy(from, items, n.at);
        items.append(jump);
        return block(items);
    }
    case semantic_node::Kind::indirect_goto_statement: {
        /* [ext:gnu_labels_as_values]: no object's destructor runs: every
           possible target (a label whose address is taken) is in the
           scope of each object live here, which the analysis checked
           (check_indirect_gotos, clang's "cannot jump from this indirect
           goto statement to one of its possible targets"; V8's regexp
           interpreter dispatches so with its registers and backtrack
           stack live) */
        uint32_t address = expression(n.a);
        if (!address)
            return 0;
        return cc::ast_builder_goto_indirect(c, address);
    }
    case semantic_node::Kind::break_statement:
    case semantic_node::Kind::continue_statement: {
        bool is_break = n.kind == semantic_node::Kind::break_statement;
        int op = cc::AST_NODE_CONTINUE;
        if (is_break)
            op = cc::AST_NODE_BREAK;
        uint32_t jump = cc::ast_builder_node(c, op, void_type, 0, 0, 0, 0, 0);
        size_t mark = leaving(is_break);
        if (!is_break && mark && live[mark - 1].continue_label) {
            /* to the step, the condition's variable still live */
            jump =
                cc::ast_builder_node(c, cc::AST_NODE_GOTO, void_type,
                                     live[mark - 1].continue_label, 0, 0, 0, 0);
            mark = live[mark - 1].continue_mark;
        }
        if (mark >= live.size())
            return jump;
        owned_array<uint32_t> items;
        destroy(mark, items, n.at);
        items.append(jump);
        return block(items);
    }
    case semantic_node::Kind::return_statement: {
        uint32_t value = 0;
        /* (the value is the result object itself, built in place) */
        bool in_result = false;
        owned_array<uint32_t> items, after;
        if (n.op == 1) {
            /* [[clang::musttail]]: the call and nothing after it */
            if (n.a)
                value = full_expression(n.a, false, items, after, true);
            if (!value)
                return 0;
            if (leaving_objects() || !items.empty() || !after.empty() ||
                returned_in_place.unqualified() ||
                !cc::ast_builder_musttail(c, value))
                return fail("a musttail call code generation cannot guarantee "
                            "(an object or temporary to destroy or hold, a "
                            "result returned in memory, a builtin)",
                            n.at);
            return cc::ast_builder_node(c, cc::AST_NODE_RETURN, void_type,
                                        value, 0, 0, 0, 0);
        }
        if (n.a && named_return && returned_variable(n.a) == named_return) {
            /* the variable is the result object: its bytes are the
               result, and it is not destroyed */
            value = result_node(
                type(analysis.entity_table[named_return].type, n.at));
            in_result = true;
        } else if (n.a && returned_in_place.unqualified()) {
            /* [stmt.return]/3, [abi:calls]: built in the result object */
            collection k = collect(true);
            cc::ast_qualified_type t = type(returned_in_place, n.at);
            uint32_t at = c_local(c, pointer_to(t));
            uint32_t made =
                initialize_into(at, returned_in_place, t, n.a, true);
            if (!made)
                return 0;
            std::array<uint32_t, 3> stmts = {
                c_declare(c, at, address_of(result_node(t), pointer_to(t))),
                c_statement(c, made),
                cc::ast_builder_node(c, cc::AST_NODE_EXPRESSION, t,
                                     result_node(t), 0, 0, 0, 0)};
            value = statement_expression(t, block(stmts.data(), 3));
            collected(k, items, after);
            if (!value)
                return 0;
            in_result = true;
        } else if (n.a &&
                   node(n.a).kind == semantic_node::Kind::initializer_list) {
            /* a class's result initialized by a braced-init-list
               ([stmt.return]/2, [dcl.init.list]/3.4): its value; the
               temporaries of its full-expression ([class.temporary]/4)
               made before it and destroyed after */
            collection k = collect(true);
            if (piecewise_initializer(n.a)) {
                cc::ast_qualified_type t = type(node(n.a).type, n.at);
                uint32_t temp = c_local(c, t);
                uint32_t made = initialize_into(temp, node(n.a).type, t, n.a);
                if (!made)
                    return 0;
                std::array<uint32_t, 3> stmts = {
                    c_declare(c, temp), c_statement(c, made),
                    cc::ast_builder_node(c, cc::AST_NODE_EXPRESSION, t,
                                         c_variable(c, temp, t), 0, 0, 0, 0)};
                value = statement_expression(t, block(stmts.data(), 3));
            } else {
                value = compound_literal(n.a);
            }
            collected(k, items, after);
            if (!value)
                return 0;
        } else if (n.a) {
            value = full_expression(n.a, false, items, after, true);
            if (!value)
                return 0;
        }
        if (!leaving_objects() && items.empty())
            return cc::ast_builder_node(c, cc::AST_NODE_RETURN, void_type,
                                        value, 0, 0, 0, 0);
        /* [stmt.return]/3: "The copy-initialization of the result of the
           call is sequenced before the destruction of temporaries at the
           end of the full-expression established by the operand of the
           return statement, which, in turn, is sequenced before the
           destruction of local variables ([stmt.jump]) of the block
           enclosing the return statement." */
        uint32_t result = 0;
        if (value && in_result) {
            /* the result object built, then the destructions, which may
               update it (LLVM's TrackingVH unlinking a local's handle
               from the list the result's handles are in): never a copy
               of its bytes held across them and stored back */
            cc::ast_qualified_type t = type_of(value);
            items.append(c_statement(c, value));
            result = result_node(t);
        } else if (value && ast_unqualified_type(type_of(value)) != void_type) {
            cc::ast_qualified_type t = type_of(value);
            uint32_t held = c_local(c, t);
            items.append(c_declare(c, held, value));
            result = c_variable(c, held, t);
        } else if (value) {
            items.append(c_statement(c, value));
        }
        for (uint32_t a : after)
            items.append(a);
        if (n.a && named_return && returned_variable(n.a) == named_return)
            for (const scope_record &r : live)
                if (r.in_result)
                    items.append(c_statement(c, guard_clear(r.guard)));
        destroy(0, items, n.at);
        items.append(cc::ast_builder_node(c, cc::AST_NODE_RETURN, void_type,
                                          result, 0, 0, 0, 0));
        return block(items);
    }
    default:
        return fail("a statement of this kind", n.at);
    }
}

} // namespace cplusplus::lowering
