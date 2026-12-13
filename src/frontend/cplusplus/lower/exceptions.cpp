/* exceptions.cpp: throw-expressions, try-blocks and handlers, the destruction of objects when an exception unwinds (lower-internal.h; doc/PLAN-vir-eh.md E8) */
#include <array>
#include "lower-internal.h"
#include "frontend/cplusplus/print.h"

namespace cplusplus::lowering
{

/*
 * C++14's [except.spec]/9: "Whenever an exception of type E is thrown and the search for a handler
 * encounters the outermost block of a function with an exception specification that does not allow
 * E, then, if the function definition has a dynamic-exception-specification, the function
 * std::unexpected() is called": as clang, the body in a try block whose one handler is a filter of
 * the types allowed (an LSDA filter: the search stops at the function only for a type it does not
 * allow, so one it allows that nothing catches terminates before any unwinding, [except.handle]/9),
 * entered with the exception the unwinder delivered and calling __cxa_call_unexpected with it.  The
 * run-time library calls std::unexpected() and checks what it throws against the same filter: an
 * exception allowed is thrown on, another is replaced by std::bad_exception when the specification
 * allows that (C++14 15.5.2 except.unexpected, paragraphs 2-3), else std::terminate().
 */
uint32_t CLowering::filter_type(const ExceptionSpecification &allowed,
                                uint32_t i, TokenIndex at)
{
    QualifiedType t =
        QualifiedType::make(analysis.exception_type(allowed, i), cv_none);
    /* ([except.handle]/3: a type T& matches as one of T) */
    const struct Type &r = record(t);
    if (r.kind == Type::Kind::LvalueReference ||
        r.kind == Type::Kind::RvalueReference)
        t = r.operand;
    return typeinfo(t.unqualified(), at);
}

/* the function that destroys what a guard points to: void f(void **g) { if (*g) ~T(*g); }; with_vtt,
   *g points to the pair of the object and the sub-VTT its base object destructor takes */
uint32_t CLowering::unwind_function(EntityIndex destructor,
                                    QualifiedType object, TokenIndex at,
                                    bool with_vtt)
{
    QualifiedType element;
    element_destructor(object, element);
    uint64_t count = element_count(object, element);
    for (size_t i = 0; i < unwind_destructors.size(); i++)
        if (unwind_destructors[i] == destructor &&
            (unwind_with_vtt[i] != 0) == with_vtt && unwind_counts[i] == count)
            return unwind_functions[i];
    cc::AstQualifiedType vp = pointer_to(void_type), vpp = pointer_to(vp);
    cc::AstQualifiedType t = type(object, at), pointer = pointer_to(t);
    cc::AstQualifiedType ft =
        cc::ast_builder_type_function(c, void_type, &vpp, 1, false);
    OwnedBuffer name;
    common::buffer_string_append(name.get(), ".Lcxx_unwind");
    if (!unwind_functions.empty())
        print(name.get(), ".", static_cast<unsigned>(unwind_functions.size()));
    uint32_t f =
        cc::ast_builder_symbol(c, cc::AstSymbolFunction, name.data(),
                               name.size(), ft, cc::AstStorageStatic, 0, 0);
    cc::ast_builder_toplevel(c, f);
    unwind_function_nothrow(f, destructor);
    uint32_t g = c_local(c, vpp);
    cc::ast_builder_symbol_flags_add(c, g, cc::AstSymbolFlagParameter);
    uint32_t held = dereference(c_variable(c, g, vpp), vp);
    uint32_t self = held, vtt = 0;
    if (with_vtt) {
        uint32_t pair = cast(held, vpp, cc::AstCastPointerToPointer);
        self = dereference(pair, vp);
        uint32_t second = dereference(c_variable(c, g, vpp), vp);
        uint32_t table =
            make(cc::AstNodeIndex, vp,
                 cast(second, vpp, cc::AstCastPointerToPointer),
                 to_ptrdiff(cc::ast_builder_integer(
                     c, cc::ast_builder_type_basic(cc::AstTypeInt), 1)),
                 0, 0, cc::AstNodeFlagLvalue);
        vtt = cast(table, vpp, cc::AstCastPointerToPointer);
    }
    uint32_t destroyed = 0;
    if (count) {
        /* [class.dtor]/13: an array's elements, last first */
        cc::AstQualifiedType index_type =
            cc::ast_builder_type_basic(cc::AstTypeLong);
        cc::AstQualifiedType et = type(element, at), ep = pointer_to(et);
        uint32_t i = c_local(c, index_type);
        uint32_t one = make(
            cc::AstNodeIndex, et, cast(self, ep, cc::AstCastPointerToPointer),
            c_variable(c, i, index_type), 0, 0, cc::AstNodeFlagLvalue);
        uint32_t call = special_call(destructor, address_of(one, ep), {}, at);
        if (!call)
            return 0;
        uint32_t items[2] = {
            c_declare(c, i),
            counted_loop(i, index_type,
                         cc::ast_builder_integer(c, index_type,
                                                 static_cast<int64_t>(count)),
                         true, c_statement(c, call))};
        destroyed = block(items, 2);
    } else {
        uint32_t call = special_call(
            destructor, cast(self, pointer, cc::AstCastPointerToPointer), {},
            at, vtt);
        if (!call)
            return 0;
        destroyed = c_statement(c, call);
    }
    cleanup_body(f, g, destroyed);
    unwind_destructors.append(destructor);
    unwind_functions.append(f);
    unwind_with_vtt.append(static_cast<uint8_t>(with_vtt));
    unwind_counts.append(count);
    return f;
}

/* the body of the cleanup function f (void **g): if (*g) statement */
uint32_t CLowering::cleanup_body(uint32_t f, uint32_t g, uint32_t statement)
{
    cc::AstQualifiedType vp = pointer_to(void_type), vpp = pointer_to(vp);
    uint32_t guarded = if_statement(
        truth(dereference(c_variable(c, g, vpp), vp)), statement, 0);
    uint32_t body = block(&guarded, 1);
    struct cc::Node &b = cc::ast_builder_ast(c)->nodes[body];
    b.a = cc::ast_builder_list(c, &g, 1);
    b.aux = 1;
    cc::ast_builder_symbol_body(c, f, body);
    cc::ast_builder_symbol_flags_add(c, f, cc::AstSymbolFlagDefined);
    return f;
}

/* [except.ctor]/1: "As control passes from the point where an exception is thrown to a handler, destructors
   are invoked for all automatic objects constructed since the try block was entered": the guard of the
   object in symbol s, declared (with the address as its value) in out after the object's construction */
uint32_t CLowering::guard_object(uint32_t s, QualifiedType object,
                                 EntityIndex destructor, TokenIndex at,
                                 OwnedArray<uint32_t> &out)
{
    return guard_subobject(c_variable(c, s, type(object, at)), object,
                           destructor, at, out);
}

/* the guard of the object the glvalue names, declared (with the address as its value) in out after the
   object's construction */
uint32_t CLowering::guard_subobject(uint32_t lvalue, QualifiedType object,
                                    EntityIndex destructor, TokenIndex at,
                                    OwnedArray<uint32_t> &out)
{
    if (!cc::ast_builder_exceptions_enabled(c) || !in_function)
        return 0;
    uint32_t f = unwind_function(destructor, object, at);
    if (!f)
        return 0;
    cc::AstQualifiedType vp = pointer_to(void_type), t = type(object, at);
    uint32_t address = cast(address_of(lvalue, pointer_to(t)), vp,
                            cc::AstCastPointerToPointer);
    uint32_t guard = c_local(c, vp);
    cc::ast_builder_symbol_cleanup(c, guard, f);
    out.append(c_declare(c, guard, address));
    return guard;
}

/* the unwind function f of a non-throwing destructor ([except.spec]/8) throws nothing either: its calls
   in a landing pad need no terminate pad, as clang's of the destructor (nounwind) */
void CLowering::unwind_function_nothrow(uint32_t f, EntityIndex destructor)
{
    if (record(analysis.entity_table[destructor].type).non_throwing)
        cc::ast_builder_symbol_flags_add(c, f, cc::AstSymbolFlagNothrow);
}

} // namespace cplusplus::lowering
