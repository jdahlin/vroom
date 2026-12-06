/* initialization.cpp: initialization: of an object from its initializer, temporaries, full-expressions, references, initializer lists (lower-internal.h) */
#include <array>
#include "lower-internal.h"

namespace cplusplus::lowering
{

bool c_lowering::empty_object(qualified_type t) const
{
    const struct type &r = record(t);
    return r.kind == type::Kind::class_type && analysis.empty_class(r.entity);
}

uint32_t c_lowering::result_node(cc::ast_qualified_type t)
{
    if (result_local)
        return c_variable(c, result_local, t);
    return make(cc::AST_NODE_RESULT_OBJECT, t, 0, 0, 0, 0,
                cc::AST_NODE_FLAG_LVALUE);
}

uint32_t c_lowering::store(cc::ast_qualified_type t, qualified_type object_type,
                           uint32_t object, uint32_t value)
{
    /* [class.copy.elision]/1, [abi:calls]: a class passed by address is
       built where it ends up, a call's result too */
    if (result_in_memory(object_type)) {
        /* (the call may follow, as comma operands, what is held for it) */
        owned_array<uint32_t> before;
        uint32_t made = value;
        while (cc::ast_builder_ast(c)->nodes[made].op == cc::AST_NODE_COMMA) {
            before.append(cc::ast_builder_ast(c)->nodes[made].a);
            made = cc::ast_builder_ast(c)->nodes[made].b;
        }
        if (cc::ast_builder_node_is_call(c, made)) {
            uint32_t into =
                make(cc::AST_NODE_CALL_INTO, void_type, object, made, 0, 0, 0);
            for (size_t i = before.size(); i; i--)
                into = comma(void_type, before[i - 1], into);
            return into;
        }
    }
    /* an empty class has no value: its byte may be another member's
       ([[no_unique_address]], an empty base) */
    if (empty_object(object_type))
        return comma(void_type, cast(value, void_type, cc::AST_CAST_VOID),
                     cast(object, void_type, cc::AST_CAST_VOID));
    return assign(t, object, value);
}

/* the initializer n of an object: a prvalue there initializes the object
   itself ([dcl.init]/17.6.1) */
uint32_t c_lowering::initializer(uint32_t n)
{
    uint32_t outer = result_object;
    result_object = n;
    uint32_t lowered = expression(n);
    result_object = outer;
    return lowered;
}

/* the address this function's caller passed for the parameter item names,
   handed on as the argument of the parameter type parameter */
uint32_t c_lowering::handed_on_argument(const semantic_node &item,
                                        qualified_type parameter,
                                        token_index at)
{
    uint32_t s = symbol(item.entity_a(), at);
    if (!s)
        return 0;
    cc::ast_builder_symbol_flags_add(c, s, cc::AST_SYMBOL_FLAG_USED);
    return c_variable(c, s, parameter_type(parameter, at));
}

uint32_t c_lowering::construct_at(const semantic_node &n, uint32_t object,
                                  uint32_t vtt, token_index at)
{
    owned_array<uint32_t> arguments;
    checked_span<const uint32_t> items = analysis.semantics.items(n.first);
    /* [abi:calls]: a class parameter passed by address is a temporary the
       caller constructs and destroys at the end of the full-expression */
    qualified_type function_type = analysis.entity_table[n.entity_b()].type;
    const struct type &ft = record(function_type);
    checked_span<const qualified_type> parameters =
        analysis.type_table.parameters(function_type.unqualified());
    for (uint32_t i = 0; i < n.count; i++) {
        uint32_t a = 0;
        const semantic_node &item = node(items[i]);
        if (item.kind == semantic_node::Kind::entity && item.op) {
            a = handed_on_argument(item, parameters[i], at);
        } else if (i < ft.parameter_count && collecting &&
                   nontrivial_object(parameters[i]))
            a = class_argument(items[i], parameters[i], at);
        else
            a = expression(items[i]);
        if (!a)
            return 0;
        arguments.append(a);
    }
    /* [class.copy.ctor]/11: an implicit copy or move constructor of a
       trivially copyable class, an entity only because a constructor
       template is declared beside it (/6), copies the object's bytes where
       it is called: no function of its own */
    if (n.count == 1 && analysis.entity_table[n.entity_b()].implicit &&
        ft.parameter_count == 1 && !vtt) {
        const struct type &p0 = record(parameters[0]);
        entity_index klass = analysis.entity_table[n.entity_b()].enclosing;
        /* [class.copy.ctor]/11: a copy constructor's triviality is its own:
           X(const X&) = default beside a user-provided X(X&&) is trivial */
        bool bytes_copied = analysis.trivial_copy_constructor(klass);
        if (p0.kind == type::Kind::lvalue_reference)
            bytes_copied = analysis.copy_copies_bytes(klass);
        if ((p0.kind == type::Kind::lvalue_reference ||
             p0.kind == type::Kind::rvalue_reference) &&
            record(p0.operand).kind == type::Kind::class_type &&
            record(p0.operand).entity == klass && bytes_copied) {
            cc::ast_qualified_type t = ast_unqualified_type(type_of(object));
            /* [intro.object]/8: an empty class's byte may be another
               member's ([[no_unique_address]], libc++'s unique_ptr
               deleter over its pointer): nothing to copy */
            if (analysis.empty_class(klass))
                return comma(void_type,
                             cast(arguments[0], void_type, cc::AST_CAST_VOID),
                             cast(object, void_type, cc::AST_CAST_VOID));
            return assign(t, object, dereference(arguments[0], t));
        }
    }
    uint32_t call = special_call(
        n.entity_b(), address_of(object, pointer_to(type_of(object))),
        {arguments.data(), n.count}, at, vtt);
    if (!call || !n.op)
        return call;
    /* [intro.object]/8: an empty class subobject may share its address
       with another one ([[no_unique_address]], an empty base), whose value
       zeroing its byte would destroy; it has no value to zero */
    if (empty_object(n.type))
        return call;
    /* [dcl.init]/8.2: the object is zero-initialized, then the
       implicit default constructor runs on it */
    if (holds_data_member_pointer(n.type))
        return fail("a zero-initialized object with a pointer to data member "
                    "in it",
                    n.at);
    cc::ast_qualified_type t = ast_unqualified_type(type_of(object));
    uint32_t zero = make(cc::AST_NODE_ZERO, t, 0, 0, 0, 0, 0);
    return comma(type_of(call), assign(t, object, zero), call);
}

/* [dcl.init]/17.6.1: the prvalue n initializes the object in symbol s
   (of C type t) itself: a constructor's call on it, a conditional's
   operand chosen at run time initializing it ([expr.cond]/7), else its
   value stored */
uint32_t c_lowering::initialize_into(uint32_t s, qualified_type object_type,
                                     cc::ast_qualified_type t, uint32_t n,
                                     bool through)
{
    const semantic_node &x = node(n);
    uint32_t object = c_variable(c, s, t);
    if (through)
        object = dereference(c_variable(c, s, pointer_to(t)), t);
    t = ast_unqualified_type(t);
    /* a constructor's call on an object the tree names (new's) */
    if (x.kind == semantic_node::Kind::construct && x.a)
        return expression(n);
    qualified_type element;
    element_destructor(object_type, element);
    if (x.kind == semantic_node::Kind::construct && !x.a) {
        uint64_t count = element_count(object_type, element);
        if (!count)
            return construct_at(x, object, 0, x.at);
        /* [dcl.init]/7.2: each element, first to last */
        uint32_t loop = each_element(s, t, type(element, x.at), count, false,
                                     x.entity_b(), x.at, &x, element);
        if (!loop)
            return 0;
        return statement_expression(void_type, block(&loop, 1));
    }
    /* [expr.comma]/1: the right operand initializes the object */
    if (x.kind == semantic_node::Kind::comma && !is_glvalue(x) &&
        built_in_place(object_type)) {
        uint32_t a = discard_written(x.a);
        uint32_t b = initialize_into(s, object_type, t, x.b, through);
        if (!a || !b)
            return 0;
        return comma(void_type, a, cast(b, void_type, cc::AST_CAST_VOID));
    }
    if (x.kind == semantic_node::Kind::conditional && x.b && !is_glvalue(x)) {
        uint32_t cond = truth(expression(x.a));
        conditional_depth++;
        uint32_t b = initialize_into(s, object_type, t, x.b, through);
        uint32_t c_ = initialize_into(s, object_type, t, x.c, through);
        conditional_depth--;
        if (!cond || !b || !c_)
            return 0;
        return make(cc::AST_NODE_CONDITIONAL, void_type, cond,
                    cast(b, void_type, cc::AST_CAST_VOID),
                    cast(c_, void_type, cc::AST_CAST_VOID), 0, 0);
    }
    if (x.kind == semantic_node::Kind::initializer_list &&
        piecewise_initializer(n))
        return initialize_list_into(object, object_type, t, n);
    uint32_t value = 0;
    if (x.kind == semantic_node::Kind::initializer_list)
        /* a braced-init-list's object, its value stored */
        value = compound_literal(n);
    else if (zeroed_in_place(x, object_type))
        return zero_in_place(x, object_type, object, t);
    else if (x.kind == semantic_node::Kind::zero)
        value = scalar_zero(x.type, t, x.at);
    else
        value = initializer(n);
    if (!value)
        return 0;
    return store(t, object_type, object, value);
}

bool c_lowering::zeroed_in_place(const semantic_node &x,
                                 qualified_type object_type)
{
    return x.kind == semantic_node::Kind::zero &&
           (record(object_type).kind == type::Kind::class_type ||
            record(object_type).kind == type::Kind::array) &&
           !holds_data_member_pointer(object_type);
}

/* the object itself zeroed (memset), never a temporary as large as it
   (Stockfish's FeatureTransformer, 100 MB) */
uint32_t c_lowering::zero_in_place(const semantic_node &x,
                                   qualified_type object_type, uint32_t object,
                                   cc::ast_qualified_type t)
{
    /* [intro.object]/8: an empty class's byte may be another object's (a
       DenseSetPair's key behind its empty base); zeroing it stores nothing */
    if (empty_object(object_type))
        return cast(object, void_type, cc::AST_CAST_VOID);
    cc::ast_qualified_type v = pointer_to(void_type);
    cc::ast_qualified_type size_type =
        cc::ast_builder_type_basic(cc::AST_TYPE_UNSIGNED_LONG);
    std::array<cc::ast_qualified_type, 3> parameters = {
        v, cc::ast_builder_type_basic(cc::AST_TYPE_INT), size_type};
    uint64_t size = 0;
    if (record(object_type).kind == type::Kind::class_type)
        size = analysis.entity_table[record(object_type).entity].details().size;
    else
        size = cc::ast_builder_type_size(c, type(object_type, x.at));
    std::array<uint32_t, 3> arguments = {
        address_of(object, pointer_to(t)),
        cc::ast_builder_integer(c, parameters[1], 0),
        cc::ast_builder_integer(c, size_type, static_cast<int64_t>(size))};
    uint32_t call = runtime_call(memset_function, "memset", v,
                                 parameters.data(), arguments.data(), 3);
    if (!call)
        return 0;
    return cast(call, void_type, cc::AST_CAST_VOID);
}

/* [dcl.init.aggr]/9, [except.ctor]/3: "If the initialization of an element ... exits via an exception,
   the elements already initialized are destroyed": the guard of the element the glvalue names, a class
   object with a destructor, declared before the full-expression (a cleanup variable inside the
   expression's statements is not in the walker's scopes) and set in stmts after the element's
   initialization; the caller clears the guards once the whole aggregate is initialized
   ([dcl.init.list]/5 for the array behind an initializer_list) */
void c_lowering::guard_element(uint32_t lvalue, qualified_type element,
                               token_index at, owned_array<uint32_t> &stmts,
                               owned_array<uint32_t> &aggregate_guards)
{
    qualified_type object;
    entity_index destructor = element_destructor(element, object);
    if (!destructor)
        return;
    uint32_t guard = guard_temporary(element, destructor, at);
    if (!guard)
        return;
    cc::ast_qualified_type vp = pointer_to(void_type), t = type(element, at);
    stmts.append(
        c_statement(c, assign(vp, c_variable(c, guard, vp),
                              cast(address_of(lvalue, pointer_to(t)), vp,
                                   cc::AST_CAST_POINTER_TO_POINTER))));
    aggregate_guards.append(guard);
}

bool c_lowering::piecewise_initializer(uint32_t n) const
{
    const semantic_node &x = node(n);
    if (x.kind == semantic_node::Kind::construct ||
        x.kind == semantic_node::Kind::default_member_initializer)
        return true;
    /* [dcl.init]/17.6.1, [class.copy.elision]/1: a call's (or a
       conditional's) prvalue of a class that must be built where it is
       initializes the element itself */
    if (x.kind != semantic_node::Kind::initializer_list &&
        x.kind != semantic_node::Kind::zero && !is_glvalue(x) &&
        built_in_place(x.type))
        return true;
    /* [intro.object]/8: an empty class element's byte may be another
       member's ([[no_unique_address]]); a compound literal would store a
       byte over it, store() copies nothing */
    if (x.kind != semantic_node::Kind::initializer_list &&
        x.kind != semantic_node::Kind::zero && empty_object(x.type))
        return true;
    if (x.kind == semantic_node::Kind::initializer_list) {
        checked_span<const uint32_t> items = analysis.semantics.items(x.first);
        for (uint32_t i = 0; i < x.count; i++)
            if (piecewise_initializer(items[i]))
                return true;
    }
    return false;
}

uint32_t c_lowering::initialize_list_into(uint32_t object,
                                          qualified_type object_type,
                                          cc::ast_qualified_type t, uint32_t n)
{
    const semantic_node &x = node(n);
    if (x.kind == semantic_node::Kind::construct && !x.a)
        return construct_at(x, object, 0, x.at);
    /* [dcl.init.aggr]/5.1: an element from its default member initializer
       is initialized by it as by an initializer of its own: in place */
    if (x.kind == semantic_node::Kind::default_member_initializer &&
        piecewise_initializer(x.a)) {
        uint32_t bound = aggregate_this(x);
        if (!bound)
            return 0;
        uint32_t inner = initialize_list_into(object, object_type, t, x.a);
        if (!inner)
            return 0;
        return comma(void_type, bound,
                     cast(inner, void_type, cc::AST_CAST_VOID));
    }
    if (x.kind == semantic_node::Kind::comma && !is_glvalue(x) &&
        built_in_place(object_type)) {
        uint32_t a = discard_written(x.a);
        uint32_t b = initialize_list_into(object, object_type, t, x.b);
        if (!a || !b)
            return 0;
        return comma(void_type, a, cast(b, void_type, cc::AST_CAST_VOID));
    }
    /* [expr.cond]/7: the operand chosen initializes the element */
    if (x.kind == semantic_node::Kind::conditional && x.b && !is_glvalue(x) &&
        built_in_place(object_type)) {
        uint32_t cond = truth(expression(x.a));
        conditional_depth++;
        uint32_t b = initialize_list_into(object, object_type, t, x.b);
        uint32_t c_ = initialize_list_into(object, object_type, t, x.c);
        conditional_depth--;
        if (!cond || !b || !c_)
            return 0;
        return make(cc::AST_NODE_CONDITIONAL, void_type, cond,
                    cast(b, void_type, cc::AST_CAST_VOID),
                    cast(c_, void_type, cc::AST_CAST_VOID), 0, 0);
    }
    if (x.kind == semantic_node::Kind::initializer_list) {
        checked_span<const uint32_t> items = analysis.semantics.items(x.first);
        owned_array<uint32_t> stmts;
        owned_array<uint32_t> aggregate_guards;
        if (record(object_type).kind == type::Kind::class_type) {
            entity_index ce = record(object_type).entity;
            const entity &k = analysis.entity_table[ce];
            class_type(ce, x.at);
            /* the member of a union a designator named (x.a), alone
               ([dcl.init.aggr]/3.1); else from the first */
            uint32_t first = 0;
            while (k.union_ && x.a && first < k.member_count &&
                   analysis.class_members[k.first_member + first] !=
                       x.entity_a())
                first++;
            uint32_t saved_agg_obj = aggregate_object;
            cc::ast_qualified_type saved_agg_type = aggregate_type;
            aggregate_object = object;
            aggregate_type = t;
            for (uint32_t i = first, item = 0; item < x.count; i++) {
                if (i >= k.member_count) {
                    aggregate_object = saved_agg_obj;
                    aggregate_type = saved_agg_type;
                    return fail("an initializer for no member", x.at);
                }
                entity_index member =
                    analysis.class_members[k.first_member + i];
                const entity &m = analysis.entity_table[member];
                if (m.bit_field && !m.name)
                    continue;
                cc::ast_qualified_type mt = type(m.type, x.at);
                uint32_t field =
                    cc::ast_builder_member(c, object, c_fields[member], mt);
                uint32_t one =
                    initialize_list_into(field, m.type, mt, items[item++]);
                if (!one) {
                    aggregate_object = saved_agg_obj;
                    aggregate_type = saved_agg_type;
                    return 0;
                }
                stmts.append(c_statement(c, one));
                guard_element(
                    cc::ast_builder_member(c, object, c_fields[member], mt),
                    m.type, x.at, stmts, aggregate_guards);
            }
            aggregate_object = saved_agg_obj;
            aggregate_type = saved_agg_type;
            for (uint32_t g : aggregate_guards)
                stmts.append(c_statement(c, guard_clear(g)));
            return statement_expression(void_type, block(stmts));
        }
        if (record(object_type).kind == type::Kind::array) {
            qualified_type et = record(object_type).operand;
            cc::ast_qualified_type elem_t = type(et, x.at);
            cc::ast_qualified_type ptr_t = pointer_to(elem_t);
            cc::ast_qualified_type idx_t =
                cc::ast_builder_type_basic(cc::AST_TYPE_LONG);
            for (uint32_t i = 0; i < x.count; i++) {
                uint32_t base = cast(address_of(object, pointer_to(t)), ptr_t,
                                     cc::AST_CAST_POINTER_TO_POINTER);
                uint32_t idx =
                    cc::ast_builder_integer(c, idx_t, static_cast<int64_t>(i));
                uint32_t elem = make(cc::AST_NODE_INDEX, elem_t, base, idx, 0,
                                     0, cc::AST_NODE_FLAG_LVALUE);
                uint32_t one = initialize_list_into(elem, et, elem_t, items[i]);
                if (!one)
                    return 0;
                stmts.append(c_statement(c, one));
                uint32_t again = make(cc::AST_NODE_INDEX, elem_t, base, idx, 0,
                                      0, cc::AST_NODE_FLAG_LVALUE);
                guard_element(again, et, x.at, stmts, aggregate_guards);
            }
            for (uint32_t g : aggregate_guards)
                stmts.append(c_statement(c, guard_clear(g)));
            return statement_expression(void_type, block(stmts));
        }
    }
    uint32_t value = 0;
    if (x.kind == semantic_node::Kind::initializer_list)
        value = compound_literal(n);
    else if (zeroed_in_place(x, object_type))
        return zero_in_place(x, object_type, object, ast_unqualified_type(t));
    else if (x.kind == semantic_node::Kind::zero &&
             record(x.type).kind != type::Kind::class_type)
        value = scalar_zero(x.type, t, x.at);
    else
        value = initializer(n);
    if (!value)
        return 0;
    return store(ast_unqualified_type(t), object_type, object, value);
}

/* [dcl.init]/6: "To zero-initialize an object ... of scalar type T means
   the object is initialized to the value obtained by converting the
   integer literal 0 to T" */
uint32_t c_lowering::scalar_zero(qualified_type object,
                                 cc::ast_qualified_type u, token_index at)
{
    const struct type &r = record(object);
    uint32_t zero = cc::ast_builder_integer(
        c, cc::ast_builder_type_basic(cc::AST_TYPE_INT), 0);
    if (r.kind == type::Kind::pointer)
        return cast(zero, u, cc::AST_CAST_NULL_POINTER);
    if (r.kind == type::Kind::pointer_to_member)
        return null_member_pointer(object, at);
    if (r.kind == type::Kind::fundamental &&
        fundamental_type_is_floating(r.fundamental))
        return cast(zero, u, cc::AST_CAST_INTEGER_TO_FLOAT);
    return cast(zero, u, cc::AST_CAST_INTEGER);
}

/* [basic.lval]/7: a class prvalue where a glvalue is wanted, materialized
   in a temporary of the full-expression ([class.temporary]/2) */
uint32_t c_lowering::temporary_object(uint32_t n)
{
    const semantic_node &x = node(n);
    if (!collecting)
        return fail("a class temporary outside a statement", x.at);
    if (static_glvalue)
        return fail("a temporary extended through a member at static storage",
                    x.at);
    cc::ast_qualified_type t = type(x.type, x.at);
    uint32_t held = full_expression_temporary(t);
    entity_index destructor =
        analysis.entity_table[record(x.type).entity].details().destructor;
    uint32_t flag = 0, guard = 0;
    if (destructor) {
        flag = constructed_flag();
        guard = guard_temporary(x.type, destructor, x.at);
    }
    uint32_t made = mark_constructed(initialize_into(held, x.type, t, n), flag);
    if (!made)
        return 0;
    if (guard)
        made = comma(void_type, made, guard_set(guard, held, t));
    if (destructor)
        destroyed_temporary(x, held, x.at, flag, guard);
    cc::ast_qualified_type pointer = pointer_to(t);
    uint32_t variable = c_variable(c, held, t);
    return dereference(comma(pointer, made, address_of(variable, pointer)), t);
}

const semantic_node *c_lowering::backing_array(uint32_t init) const
{
    const semantic_node &x = node(init);
    if (x.kind != semantic_node::Kind::initializer_list || x.count != 2 ||
        record(x.type).kind != type::Kind::class_type)
        return nullptr;
    /* (the initializer_list's pointer: its conversion is marked as a read
       of the array's compound literal) */
    const semantic_node &first = node(analysis.semantics.items(x.first)[0]);
    if (first.kind != semantic_node::Kind::conversion ||
        static_cast<conversion_kind>(first.op) !=
            conversion_kind::lvalue_to_rvalue ||
        node(first.a).kind != semantic_node::Kind::compound_literal)
        return nullptr;
    return &node(node(first.a).a);
}

/* the object _ZGR<static_owner>_ of type t
   ([abi:mangling-special-temporaries]), weak where static_owner's copies
   link as one */
uint32_t c_lowering::reference_temporary_symbol(cc::ast_qualified_type t,
                                                token_index at)
{
    owned_buffer zgr;
    if (!itanium_reference_temporary_name(analysis, tokens.pp, static_owner,
                                          static_temporaries, zgr.get()))
        return fail("an entity whose symbol is not mangled", at);
    static_temporaries++;
    owned_buffer written;
    if (target_id == pp::PP_DARWIN)
        common::buffer_string_append(written.get(), "_");
    common::buffer_append(written.get(), zgr.data(), zgr.size());
    entity_index named = enclosing_function(static_owner);
    if (!named)
        named = static_owner;
    int storage = cc::AST_STORAGE_NONE;
    uint32_t linked = 0;
    symbol_linkage(named, storage, linked);
    uint32_t flags = cc::AST_SYMBOL_FLAG_ADDRESS_TAKEN;
    if (linked & cc::AST_SYMBOL_FLAG_WEAK)
        flags |= cc::AST_SYMBOL_FLAG_GLOBAL | cc::AST_SYMBOL_FLAG_WEAK |
                 cc::AST_SYMBOL_FLAG_COMDAT;
    else
        storage = cc::AST_STORAGE_STATIC;
    bool weak = flags & cc::AST_SYMBOL_FLAG_WEAK;
    uint32_t depth = 1;
    if (weak)
        depth = 0;
    uint32_t s = cc::ast_builder_symbol(c, cc::AST_SYMBOL_VARIABLE, zgr.data(),
                                        zgr.size(), t, storage, flags, depth);
    if (weak)
        cc::ast_builder_toplevel(c, s);
    cc::ast_builder_symbol_assembler_name(c, s, written.data(), written.size());
    cc::ast_builder_symbol_flags_add(c, s, cc::AST_SYMBOL_FLAG_DEFINED);
    if (weak)
        /* (a weak definition has a value: zero until initialized) */
        cc::ast_builder_symbol_body(c, s,
                                    make(cc::AST_NODE_ZERO, t, 0, 0, 0, 0, 0));
    cc::ast_builder_symbol_keep(c, s);
    return s;
}

/* the backing array n of a static std::initializer_list, an object of
   static storage the dynamic initialization constructs */
uint32_t c_lowering::static_array(uint32_t n)
{
    const semantic_node &x = node(n);
    qualified_type element;
    if (!static_owner)
        return fail("a static initializer_list outside a static object", x.at);
    bool destroyed = element_destructor(x.type, element) != 0;
    /* (written when the program runs: not in read-only data, though its
       elements are const) */
    cc::ast_qualified_type t = ast_unqualified_type(type(x.type, x.at));
    const struct type &array = record(x.type);
    cc::ast_qualified_type element_type =
        ast_unqualified_type(type(array.operand, x.at));
    t = cc::ast_builder_type_array(c, element_type, array.bound, true);
    uint32_t s = reference_temporary_symbol(t, x.at);
    if (!s)
        return 0;
    const semantic_node *outer = static_backing;
    static_backing = nullptr;
    uint32_t made = initialize_into(s, x.type, t, n);
    static_backing = outer;
    if (!made)
        return 0;
    cc::ast_qualified_type pointer = pointer_to(t);
    if (destroyed) {
        /* [class.temporary]/6: the array lives as the list does; its
           elements are destroyed at exit, as a static array's */
        uint32_t f = generated_function("__cxx_global_array_dtor");
        uint32_t loop = destruction(s, x.type, x.at);
        if (!loop)
            return 0;
        cc::ast_builder_symbol_body(c, f, block(&loop, 1));
        cc::ast_builder_symbol_flags_add(c, f, cc::AST_SYMBOL_FLAG_DEFINED);
        uint32_t registered = destructor_registration(
            f, cc::ast_builder_type_function(c, void_type, nullptr, 0, false),
            cast(cc::ast_builder_integer(
                     c, cc::ast_builder_type_basic(cc::AST_TYPE_LONG), 0),
                 pointer_to(void_type), cc::AST_CAST_INTEGER_TO_POINTER),
            analysis.entity_table[static_owner].c11_thread_local);
        if (!registered)
            return 0;
        made = comma(pointer, made, registered);
    }
    return dereference(
        comma(pointer, made, address_of(c_variable(c, s, t), pointer)), t);
}

uint32_t c_lowering::array_temporary(uint32_t n)
{
    const semantic_node &x = node(n);
    cc::ast_qualified_type t = type(x.type, x.at);
    uint32_t held = full_expression_temporary(t);
    uint32_t flag = constructed_flag();
    qualified_type element;
    entity_index destructor = element_destructor(x.type, element);
    uint32_t guard = 0;
    if (destructor)
        guard = guard_temporary(x.type, destructor, x.at);
    uint32_t made = mark_constructed(initialize_into(held, x.type, t, n), flag);
    if (!made)
        return 0;
    if (guard)
        made = comma(void_type, made, guard_set(guard, held, t));
    destroyed_temporary(x, held, x.at, flag, guard);
    cc::ast_qualified_type pointer = pointer_to(t);
    uint32_t variable = c_variable(c, held, t);
    return dereference(comma(pointer, made, address_of(variable, pointer)), t);
}

entity_index c_lowering::element_destructor(qualified_type type,
                                            qualified_type &object) const
{
    return analysis.element_destructor(type, object);
}

bool c_lowering::has_mutable_subobject(qualified_type type) const
{
    qualified_type object = type;
    while (record(object).kind == type::Kind::array)
        object = record(object).operand;
    if (record(object).kind != type::Kind::class_type)
        return false;
    const entity &k = analysis.entity_table[record(object).entity];
    for (entity_index member : analysis.members_of(k)) {
        const entity &m = analysis.entity_table[member];
        if (m.mutable_member || has_mutable_subobject(m.type))
            return true;
    }
    return false;
}

uint32_t c_lowering::full_expression_temporary(cc::ast_qualified_type t)
{
    uint32_t temporary = cc::ast_builder_symbol(
        c, cc::AST_SYMBOL_VARIABLE, "", 0, t, cc::AST_STORAGE_AUTO,
        cc::AST_SYMBOL_FLAG_ADDRESS_TAKEN, 1);
    temporaries.append(c_declare(c, temporary));
    return temporary;
}

bool c_lowering::take_extended(const semantic_node &n)
{
    if (&n == extended_temporary) {
        extended_temporary = nullptr;
        return true;
    }
    for (const semantic_node *m : extended_members)
        if (m == &n)
            return true;
    return false;
}

const semantic_node *c_lowering::bound_temporary(uint32_t reference) const
{
    const semantic_node *root = &node(node(reference).a);
    bool through_base = false;
    for (;;) {
        /* a member of a class prvalue, or of such a member (an xvalue,
           [expr.ref]/6.2): a subobject of the temporary */
        if (root->kind == semantic_node::Kind::member &&
            (!is_glvalue(node(root->a)) ||
             node(root->a).kind == semantic_node::Kind::member)) {
            root = &node(root->a);
            continue;
        }
        if (root->kind != semantic_node::Kind::indirection)
            return root;
        const semantic_node &operand = node(root->a);
        /* [dcl.init.ref]/5.3: a base class subobject of the temporary,
           *(Base *)&temporary, through each base on the way: the temporary
           is what lives on */
        if (operand.kind == semantic_node::Kind::conversion &&
            static_cast<conversion_kind>(operand.op) ==
                conversion_kind::derived_to_base &&
            node(operand.a).kind == semantic_node::Kind::address) {
            root = &node(node(operand.a).a);
            through_base = true;
            continue;
        }
        /* [class.temporary]/6.6: a cast to a reference, *&prvalue
           ([expr.static.cast]/4), designates the prvalue's temporary; a
           cast of such a cast, what the inner one designates */
        if (operand.kind == semantic_node::Kind::address && operand.a) {
            const semantic_node &designated = node(operand.a);
            if (!is_glvalue(designated))
                return &designated;
            if (designated.kind == semantic_node::Kind::indirection) {
                root = &designated;
                continue;
            }
        }
        /* the temporary a class prvalue is materialized into */
        if (through_base && !is_glvalue(operand) &&
            record(operand.type).kind == type::Kind::class_type)
            return &operand;
        return root;
    }
}

/* [class.temporary]/6: a temporary bound to a reference member in an
   aggregate's braced-init-list lives as long as the reference */
void c_lowering::extend_members(uint32_t list)
{
    const semantic_node &x = node(list);
    /* (op 1: from parentheses, which extend nothing) */
    if (x.kind != semantic_node::Kind::initializer_list || x.op)
        return;
    checked_span<const uint32_t> items = analysis.semantics.items(x.first);
    for (uint32_t i = 0; i < x.count; i++) {
        if (node(items[i]).kind == semantic_node::Kind::bind_reference)
            extended_members.append(bound_temporary(items[i]));
        else
            extend_members(items[i]);
    }
}

void c_lowering::destroyed_temporary(const semantic_node &n, uint32_t temporary,
                                     token_index at, uint32_t flag,
                                     uint32_t guard)
{
    if (!take_extended(n)) {
        uint32_t destroyed = destruction(temporary, n.type, at);
        if (destroyed && guard) {
            /* the lowering destroys it here: the unwinding cleanup is off */
            std::array<uint32_t, 2> items = {c_statement(c, guard_clear(guard)),
                                             destroyed};
            destroyed = block(items.data(), 2);
        }
        if (destroyed)
            destructions.append(if_constructed(destroyed, flag));
        return;
    }
    /* [class.temporary]/6: "The temporary object to which the reference
       is bound ... persists for the lifetime of the reference" */
    scope_record r;
    r.kind = scope_record::Kind::object;
    r.symbol = temporary;
    r.object_type = n.type;
    r.flag = flag;
    r.guard = guard;
    r.owner = declaring;
    live.append(r);
}

/* the automatic variable a return statement's operand copies (a copy
   constructor's call on it, as [class.copy.elision]/1.1 allows to omit),
   0 if it is not one */
entity_index c_lowering::returned_variable(uint32_t operand) const
{
    if (!operand)
        return 0;
    const semantic_node &n = node(operand);
    uint32_t argument = 0;
    if (n.kind == semantic_node::Kind::conversion &&
        static_cast<conversion_kind>(n.op) == conversion_kind::lvalue_to_rvalue)
        /* a class trivially copyable but non-trivial for the purposes of
           calls (a non-trivial destructor): its copy is the bytes, still
           elided as clang does */
        argument = n.a;
    else if (n.kind != semantic_node::Kind::construct || n.a || n.count != 1)
        return 0;
    else
        argument = analysis.semantics.items(n.first)[0];
    if (node(argument).kind == semantic_node::Kind::bind_reference)
        argument = node(argument).a;
    const semantic_node &named = node(argument);
    if (named.kind != semantic_node::Kind::entity)
        return 0;
    const entity &x = analysis.entity_table[named.entity_a()];
    if (x.kind != entity::Kind::variable || !x.automatic ||
        x.type.unqualified() != n.type.unqualified() || x.type.cv() ||
        analysis.entity_table[x.enclosing].parameter_scope)
        return 0;
    return named.entity_a();
}

/* [class.copy.elision]/1.1 as clang applies it: every return statement
   names the same variable */
void c_lowering::find_named_return(uint32_t statement, entity_index &found,
                                   bool &mixed) const
{
    if (!statement || statement >= analysis.semantics.size())
        return;
    const semantic_node &n = node(statement);
    if (n.kind < semantic_node::Kind::block ||
        n.kind > semantic_node::Kind::null_statement)
        return;
    if (n.kind == semantic_node::Kind::return_statement) {
        entity_index e = returned_variable(n.a);
        if (!e || (found && found != e))
            mixed = true;
        found = e;
        return;
    }
    if (n.kind == semantic_node::Kind::block ||
        n.kind == semantic_node::Kind::declarations) {
        checked_span<const uint32_t> items = analysis.semantics.items(n.first);
        for (uint32_t i = 0; i < n.count; i++)
            find_named_return(items[i], found, mixed);
        return;
    }
    if (n.kind == semantic_node::Kind::declaration_statement)
        return;
    /* [except.pre]: the handlers are the list, the try block is a */
    if (n.kind == semantic_node::Kind::try_statement) {
        checked_span<const uint32_t> handlers =
            analysis.semantics.items(n.first);
        for (uint32_t i = 0; i < n.count; i++)
            find_named_return(handlers[i], found, mixed);
    }
    find_named_return(n.a, found, mixed);
    find_named_return(n.b, found, mixed);
    find_named_return(n.c, found, mixed);
    find_named_return(n.d, found, mixed);
}

/* [expr.call]/7: an argument of a class constructed as the parameter: its
   address, or [impl.clang] for one passed as C's struct the bytes of a
   temporary, which the caller does not destroy (the function called
   does: destroyed_by_callee) */
uint32_t c_lowering::class_argument(uint32_t argument, qualified_type parameter,
                                    token_index at)
{
    if (passed_indirectly(parameter))
        return indirect_argument(argument, parameter, at);
    /* a placement argument kept for the deallocation function: its saved bits */
    for (size_t i = 0; i < saved_arguments.size(); i++)
        if (saved_arguments[i] == argument)
            return saved_argument(i);
    const semantic_node &x = node(argument);
    cc::ast_qualified_type t = type(x.type, at);
    uint32_t held = full_expression_temporary(t);
    uint32_t made = initialize_into(held, x.type, t, argument);
    if (!made)
        return 0;
    cc::ast_qualified_type value = ast_unqualified_type(t);
    return comma(value, made, c_variable(c, held, t));
}

/* [expr.call]/7: "When a function is called, each parameter is
   initialized with its corresponding argument"; [abi:calls]: a class
   passed by address is a temporary the caller constructs, whose address
   is the argument, destroyed at the end of the full-expression
   ([class.temporary]/4; clang's, as Itanium's caller-destroyed rule).
   (construct the temporary, &temporary) */
uint32_t c_lowering::indirect_argument(uint32_t argument,
                                       qualified_type parameter, token_index at)
{
    /* a placement argument kept for the deallocation function: its temporary */
    for (size_t i = 0; i < saved_arguments.size(); i++)
        if (saved_arguments[i] == argument)
            return address_of(saved_argument(i),
                              pointer_to(type(parameter, at)));
    uint32_t held = temporary_object(argument);
    if (!held)
        return 0;
    return address_of(held, pointer_to(type(parameter, at)));
}

uint32_t c_lowering::full_expression(uint32_t e, bool discarded,
                                     owned_array<uint32_t> &before,
                                     owned_array<uint32_t> &after,
                                     bool in_block)
{
    collection k = collect(in_block);
    uint32_t lowered = 0;
    if (discarded)
        lowered = discard(e);
    else
        lowered = initializer(e);
    collected(k, before, after);
    return lowered;
}

c_lowering::collection c_lowering::collect(bool in_block)
{
    collection k;
    k.outer = collecting;
    k.outer_in_block = temporaries_in_block;
    temporaries_in_block = in_block;
    k.first = temporaries.size();
    k.first_destruction = destructions.size();
    collecting = true;
    return k;
}

void c_lowering::collected(const collection &k, owned_array<uint32_t> &before,
                           owned_array<uint32_t> &after)
{
    collecting = k.outer;
    temporaries_in_block = k.outer_in_block;
    for (size_t i = k.first; i < temporaries.size(); i++)
        before.append(temporaries[i]);
    /* [class.temporary]/5: destroyed in the reverse order of their
       construction */
    for (size_t i = destructions.size(); i-- > k.first_destruction;)
        after.append(destructions[i]);
    temporaries.resize(k.first);
    destructions.resize(k.first_destruction);
}

/* [intro.execution]/5: a full-expression where C wants an expression (a
   condition, a for statement's step): ({ temporaries; T r = e;
   destructions; r; }), a glvalue's address held instead of its value */
uint32_t c_lowering::full_value(uint32_t e, bool discarded)
{
    owned_array<uint32_t> items, after;
    uint32_t value = full_expression(e, discarded, items, after);
    if (!value || (items.empty() && after.empty()))
        return value;
    cc::ast_qualified_type t = type_of(value);
    if (discarded || ast_unqualified_type(t) == void_type) {
        items.append(c_statement(c, value));
        for (uint32_t a : after)
            items.append(a);
        return statement_expression(void_type, block(items));
    }
    bool lvalue =
        cc::ast_builder_ast(c)->nodes[value].flags & cc::AST_NODE_FLAG_LVALUE;
    cc::ast_qualified_type held_type = ast_unqualified_type(t);
    if (lvalue) {
        held_type = pointer_to(t);
        value = address_of(value, held_type);
    }
    uint32_t held = c_local(c, held_type);
    items.append(c_declare(c, held, value));
    for (uint32_t a : after)
        items.append(a);
    items.append(cc::ast_builder_node(c, cc::AST_NODE_EXPRESSION, held_type,
                                      c_variable(c, held, held_type), 0, 0, 0,
                                      0));
    uint32_t result = statement_expression(held_type, block(items));
    if (!lvalue)
        return result;
    return dereference(result, t);
}

/* [class.temporary]/6: whether the binding n is the initializer root of
   a static variable's, or a reference member's in its braced list: the
   temporary lives as long as the variable */
bool c_lowering::extends_to_static_owner(uint32_t root,
                                         const semantic_node &n) const
{
    const semantic_node &x = node(root);
    if (&x == &n)
        return true;
    if (x.kind != semantic_node::Kind::initializer_list || x.op)
        return false;
    checked_span<const uint32_t> items = analysis.semantics.items(x.first);
    for (uint32_t i = 0; i < x.count; i++)
        if (extends_to_static_owner(items[i], n))
            return true;
    return false;
}

/* [dcl.init.ref]: the address of the object a reference is bound to; a
   prvalue's is a temporary's ([class.temporary]), the enclosing block's
   object as C's compound literal is */
uint32_t c_lowering::bind_reference(const semantic_node &n)
{
    cc::ast_qualified_type pointer = type(n.type, n.at);
    const semantic_node &bound = node(n.a);
    if (is_glvalue(bound)) {
        static_glvalue = static_owner && &n == &node(static_root);
        uint32_t a = object(n.a);
        static_glvalue = false;
        if (!a)
            return 0;
        return address_of(a, pointer);
    }
    if (!in_function)
        return fail("a temporary bound to a reference of static storage", n.at);
    if (static_owner && extends_to_static_owner(static_root, n))
        return static_temporary(n, pointer);
    entity_index cls = record(bound.type).entity;
    if (record(bound.type).kind == type::Kind::class_type &&
        (analysis.entity_table[cls].details().destructor ||
         (built_in_place(bound.type) &&
          bound.kind == semantic_node::Kind::call))) {
        /* [class.temporary]/4 and /6: a temporary with a destructor,
           destroyed by the full-expression or as the reference dies: the
           object construct() or call() made */
        uint32_t held = object(n.a);
        if (!held)
            return 0;
        return address_of(held, pointer);
    }
    if (built_in_place(bound.type) &&
        bound.kind == semantic_node::Kind::construct && collecting) {
        /* constructed in its temporary, never copied there */
        uint32_t held = temporary_object(n.a);
        if (!held)
            return 0;
        return address_of(held, pointer);
    }
    qualified_type element;
    if (record(bound.type).kind == type::Kind::array &&
        element_destructor(bound.type, element)) {
        /* [class.temporary]/4: an array whose elements have destructors,
           destroyed as one object */
        if (!collecting)
            return fail("an array temporary with destructors outside a "
                        "statement",
                        n.at);
        uint32_t held = array_temporary(n.a);
        if (!held)
            return 0;
        return address_of(held, pointer);
    }
    uint32_t literal = compound_literal(n.a);
    if (!literal)
        return 0;
    return make(cc::AST_NODE_ADDRESS, pointer, literal, 0, 0, 0, 0);
}

/* [class.temporary]/6, [basic.stc.static]: the prvalue a namespace-scope
   reference is initialized by, held in an object of static storage
   _ZGR<the variable's name>_ ([abi:mangling-special-temporaries]) constructed by the initialization, its
   destructor registered with __cxa_atexit */
uint32_t c_lowering::static_temporary(const semantic_node &n,
                                      cc::ast_qualified_type pointer)
{
    const semantic_node &bound = node(n.a);
    qualified_type element;
    if (record(bound.type).kind == type::Kind::array &&
        element_destructor(bound.type, element))
        return fail("a static reference to an array temporary with "
                    "destructors",
                    n.at);
    cc::ast_qualified_type t = type(bound.type, bound.at);
    uint32_t s = reference_temporary_symbol(t, n.at);
    if (!s)
        return 0;
    uint32_t made = initialize_into(s, bound.type, t, n.a);
    if (!made)
        return 0;
    uint32_t address = address_of(c_variable(c, s, t), pointer);
    if (record(bound.type).kind == type::Kind::class_type) {
        entity_index destructor =
            analysis.entity_table[record(bound.type).entity]
                .details()
                .destructor;
        if (destructor) {
            uint32_t registered = destructor_registration(
                special_callee(destructor, n.at), entity_type(destructor, n.at),
                address_of(c_variable(c, s, t), pointer_to(t)));
            if (!registered)
                return 0;
            made = comma(pointer, made, registered);
        }
    }
    return comma(pointer, made, address);
}

/* [basic.start.static]/2: a reference of static storage bound to a
   temporary whose initializer is constant data ([class.temporary]/6: the
   temporary is constant-initialized too); one with a destructor is
   registered at start-up, so not this */
/* [class.temporary]/6: the prvalue a glvalue designates the temporary of
   through a cast to a reference ([expr.static.cast]/4: *(T *)&prvalue), or
   0; materialized: the address of it, whose type is the cast's */
uint32_t c_lowering::cast_temporary(uint32_t glvalue,
                                    uint32_t &materialized) const
{
    if (node(glvalue).kind != semantic_node::Kind::indirection)
        return 0;
    uint32_t p = node(glvalue).a;
    for (;;) {
        const semantic_node &x = node(p);
        if (x.kind == semantic_node::Kind::conversion && x.a &&
            record(x.type).kind == type::Kind::pointer) {
            p = x.a;
            continue;
        }
        if (x.kind == semantic_node::Kind::address && x.a &&
            node(x.a).kind == semantic_node::Kind::indirection) {
            /* (a cast of a cast: (A &)(const A &)A{1}) */
            p = node(x.a).a;
            continue;
        }
        if (x.kind != semantic_node::Kind::address || !x.a ||
            is_glvalue(node(x.a)))
            return 0;
        materialized = p;
        return x.a;
    }
}

bool c_lowering::constant_extended_temporary(uint32_t binding) const
{
    const semantic_node &n = node(binding);
    if (n.kind != semantic_node::Kind::bind_reference || !n.a)
        return false;
    uint32_t materialized = 0;
    uint32_t prvalue = n.a;
    if (uint32_t whole = temporary_of_member(n.a))
        prvalue = whole;
    else if (is_glvalue(node(n.a)))
        prvalue = cast_temporary(n.a, materialized);
    if (!prvalue)
        return false;
    const semantic_node &bound = node(prvalue);
    const struct type &r = record(bound.type);
    if (r.kind == type::Kind::class_type &&
        analysis.entity_table[r.entity].details().destructor)
        return false;
    qualified_type element;
    if (r.kind == type::Kind::array && element_destructor(bound.type, element))
        return false;
    return constant_initializer(prvalue);
}

/* ... the temporary _ZGR<name>_ as data, of the type the reference refers
   to (const where it is: read-only data, as clang), and the reference's
   value: its address */
/* [class.temporary]/6: the temporary a member access designates a
   subobject of (LitType{}.value, members of members): the prvalue, 0 when
   glvalue is no such access */
uint32_t c_lowering::temporary_of_member(uint32_t glvalue) const
{
    uint32_t p = glvalue;
    if (node(p).kind != semantic_node::Kind::member)
        return 0;
    while (node(p).kind == semantic_node::Kind::member && node(p).a)
        p = node(p).a;
    if (p == glvalue || is_glvalue(node(p)))
        return 0;
    return p;
}

/* ... the temporary of a member access bound (LitType{}.value): the whole
   as data, the reference's value the member's address */
uint32_t c_lowering::extended_member_data(entity_index e, uint32_t binding,
                                          uint32_t whole)
{
    const semantic_node &n = node(binding);
    const semantic_node &bound = node(whole);
    cc::ast_qualified_type t =
        type(qualified_type::make(bound.type.unqualified(), cv_none), n.at);
    static_owner = e;
    static_root = binding;
    static_temporaries = 0;
    uint32_t s = reference_temporary_symbol(t, n.at);
    uint32_t value = 0;
    if (s)
        value = expression(whole);
    static_owner = {};
    static_root = 0;
    if (!value)
        return 0;
    cc::ast_builder_symbol_body(c, s, value);
    /* the member accesses from the whole outward */
    owned_array<uint32_t> accesses;
    for (uint32_t p = n.a; p != whole; p = node(p).a)
        accesses.append(p);
    uint32_t object = c_variable(c, s, t);
    for (size_t i = accesses.size(); i-- > 0;) {
        object = member_access(node(accesses[i]), object);
        if (!object)
            return 0;
    }
    return address_of(object, type(n.type, n.at));
}

uint32_t c_lowering::extended_temporary_data(entity_index e, uint32_t binding)
{
    const semantic_node &n = node(binding);
    if (uint32_t whole = temporary_of_member(n.a))
        return extended_member_data(e, binding, whole);
    uint32_t prvalue = n.a, materialized = 0;
    if (is_glvalue(node(n.a)))
        prvalue = cast_temporary(n.a, materialized);
    const semantic_node &bound = node(prvalue);
    /* (the cast's type, of the first reference it was bound to) */
    qualified_type referred = n.type;
    if (materialized)
        referred = node(materialized).type;
    const struct type &rt = record(referred);
    if (rt.kind == type::Kind::lvalue_reference ||
        rt.kind == type::Kind::rvalue_reference ||
        rt.kind == type::Kind::pointer)
        referred = rt.operand;
    /* [dcl.stc]/8: a mutable subobject may be written through a const
       reference, so such a temporary is writable data */
    Qualifiers cv = referred.cv();
    if (has_mutable_subobject(bound.type))
        cv = {};
    cc::ast_qualified_type t =
        type(qualified_type::make(bound.type.unqualified(), cv), n.at);
    for (const ExtendedTemporarySymbol &made : extended_temporaries)
        if (made.reference == e)
            return address_of(c_variable(c, made.symbol, made.type),
                              type(n.type, n.at));
    static_owner = e;
    static_root = binding;
    static_temporaries = 0;
    uint32_t s = reference_temporary_symbol(t, n.at);
    uint32_t value = 0;
    if (s)
        value = expression(prvalue);
    static_owner = {};
    static_root = 0;
    if (!value)
        return 0;
    cc::ast_builder_symbol_body(c, s, value);
    extended_temporaries.append({.reference = e, .symbol = s, .type = t});
    return address_of(c_variable(c, s, t), type(n.type, n.at));
}

/* the object a reference of static storage duration names when it extends
   a constant temporary (its _ZGR symbol), or 0 */
uint32_t c_lowering::extended_temporary_object(entity_index e)
{
    const entity &x = analysis.entity_table[e];
    if (x.kind != entity::Kind::variable || !is_reference(x.type) ||
        x.automatic || x.c11_thread_local || x.nonstatic_member ||
        !x.definition || !constant_extended_temporary(x.definition))
        return 0;
    if (!extended_temporary_data(e, x.definition))
        return 0;
    for (const ExtendedTemporarySymbol &made : extended_temporaries)
        if (made.reference == e)
            return c_variable(c, made.symbol, made.type);
    return 0;
}

/* the prvalue n held in a temporary of the enclosing block, as C's
   compound literal is: an initializer list as an operand */
uint32_t c_lowering::compound_literal(uint32_t n)
{
    const semantic_node &held = node(n);
    if (!in_function)
        return fail("a temporary of static storage", held.at);
    if (held.kind == semantic_node::Kind::initializer_list &&
        piecewise_initializer(n)) {
        cc::ast_qualified_type t = type(held.type, held.at);
        uint32_t temp = full_expression_temporary(t);
        uint32_t init = initialize_into(temp, held.type, t, n);
        if (!init)
            return 0;
        cc::ast_qualified_type ptr = pointer_to(t);
        return dereference(
            comma(ptr, init, address_of(c_variable(c, temp, t), ptr)), t);
    }
    uint32_t value = expression(n);
    if (!value)
        return 0;
    return compound_literal_of(value, type(held.type, held.at));
}

/* (t){value}: an object of type t initialized by an initializer node */
uint32_t c_lowering::compound_literal_of(uint32_t value,
                                         cc::ast_qualified_type t)
{
    uint32_t temporary = cc::ast_builder_symbol(
        c, cc::AST_SYMBOL_VARIABLE, "", 0, t, cc::AST_STORAGE_AUTO,
        cc::AST_SYMBOL_FLAG_ADDRESS_TAKEN, 1);
    cc::ast_builder_symbol_body(c, temporary, value);
    return make(cc::AST_NODE_COMPOUND_LITERAL, t, value, temporary, 0, 0,
                cc::AST_NODE_FLAG_LVALUE);
}

/* [dcl.init.aggr]: an array's elements in order, the rest zero */
uint32_t c_lowering::initializer_list(const semantic_node &n)
{
    if (record(n.type).kind == type::Kind::class_type) {
        /* a struct's initializer: a value per field, in order; none (0)
           for an unnamed bit-field, which is no element ([class.bit]/2) */
        owned_array<uint32_t> values;
        checked_span<const uint32_t> items = analysis.semantics.items(n.first);
        entity_index ce = record(n.type).entity;
        const entity &x = analysis.entity_table[ce];
        class_type(ce, n.at);
        entity_index complete = vptr_class;
        uint64_t at = vptr_offset;
        bool data_only = data_initialized == ce;
        data_initialized = 0;
        vptr_class = 0;
        vptr_offset = 0;
        if (!complete) {
            complete = ce;
            at = 0;
        }
        if (x.union_ && n.a) {
            /* a union's member a designator named but the first (n.a): C's
               field a, the list holding its value alone after zeros */
            uint32_t union_field = c_fields[n.entity_a()];
            for (uint32_t i = 0; i < union_field; i++)
                values.append(0);
            uint32_t e = expression(items[0]);
            if (!e)
                return 0;
            values.append(e);
            return make(
                cc::AST_NODE_INITIALIZER, type(n.type, n.at), union_field,
                cc::ast_builder_list(c, values.data(),
                                     static_cast<uint32_t>(values.size())),
                static_cast<uint32_t>(values.size()), 2, 0);
        }
        for (uint32_t i = 0, item = 0; item < n.count; i++) {
            if (i >= x.member_count)
                return fail("an initializer for no member", n.at);
            entity_index member = analysis.class_members[x.first_member + i];
            /* the padding fields before it (class_type); a primary base's
               field is first, whatever its place among the bases */
            while (values.size() <= c_fields[member])
                values.append(0);
            if (!analysis.initializer_member(member))
                continue;
            const entity &m = analysis.entity_table[member];
            entity_index data_of = 0;
            if (tail_reused[member]) {
                /* its value is an initializer of the struct the field
                   has, which only a list can be retyped to */
                data_of = record(m.type).entity;
                if (analysis.entity_table[data_of]
                        .details()
                        .virtual_base_count ||
                    node(items[item]).kind !=
                        semantic_node::Kind::initializer_list)
                    return fail("an initializer of a base whose tail padding "
                                "is reused",
                                n.at);
            }
            if (m.base_subobject) {
                vptr_class = complete;
                vptr_offset = at + m.details().offset;
            }
            data_initialized = data_of;
            uint32_t e = expression(items[item++]);
            data_initialized = 0;
            vptr_class = 0;
            vptr_offset = 0;
            if (!e)
                return 0;
            values[c_fields[member]] = e;
        }
        /* [basic.start.static]/2, [abi:class-types]: a constant dynamic
           object's virtual table pointer is part of its value, no
           constructor storing it: the address point, in the complete
           object's table, of the group at this subobject */
        const dynamic_class *dynamic = analysis.dynamic_of(ce);
        if (dynamic && !dynamic->primary_base) {
            if (analysis.entity_table[complete].details().virtual_base_count)
                return fail("a constant object with virtual bases", n.at);
            const dynamic_class *whole = analysis.dynamic_of(complete);
            uint32_t group = 0;
            while (group < whole->group_count &&
                   analysis.vtable_groups[whole->first_group + group].offset !=
                       at)
                group++;
            if (group == whole->group_count)
                return fail("a constant object's virtual table pointer", n.at);
            uint32_t point = address_point(complete, group, n.at);
            if (!point)
                return 0;
            if (values.empty())
                values.append(0);
            values[0] = cast(point, pointer_to(pointer_to(void_type)),
                             cc::AST_CAST_POINTER_TO_POINTER);
        }
        /* the members C zero-fills: a pointer to data member's null value
           is not zero bits ([abi:data-member-pointers]) */
        if (holds_data_member_pointer(n.type)) {
            for (entity_index member : analysis.members_of(x)) {
                if (c_fields[member] >= values.size() &&
                    holds_data_member_pointer(
                        analysis.entity_table[member].type))
                    return fail("a pointer to data member zero-initialized "
                                "as part of an object",
                                n.at);
            }
        }
        auto value_count = static_cast<uint32_t>(values.size());
        /* a union's: the value of field a (C's aux 2), the first */
        uint16_t aux = 0;
        if (analysis.entity_table[record(n.type).entity].union_)
            aux = 2;
        cc::ast_qualified_type made = type(n.type, n.at);
        if (data_only)
            made = data_type(ce, n.at);
        return make(cc::AST_NODE_INITIALIZER, made, 0,
                    cc::ast_builder_list(c, values.data(), value_count),
                    value_count, aux, 0);
    }
    owned_array<uint32_t> runs;
    checked_span<const uint32_t> items = analysis.semantics.items(n.first);
    if (holds_data_member_pointer(n.type) &&
        (!record(n.type).bound_known || n.count < record(n.type).bound))
        return fail("a pointer to data member zero-initialized as part of "
                    "an object",
                    n.at);
    for (uint32_t i = 0; i < n.count; i++) {
        uint32_t e = expression(items[i]);
        if (!e)
            return 0;
        runs.append(i);
        runs.append(i);
        runs.append(e);
    }
    return make(cc::AST_NODE_INITIALIZER, type(n.type, n.at), 0,
                cc::ast_builder_list(c, runs.data(),
                                     static_cast<uint32_t>(runs.size())),
                n.count, 1, 0);
}

} // namespace cplusplus::lowering
