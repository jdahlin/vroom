/* exceptions.cpp: throw-expressions, try-blocks and handlers, the destruction of objects when an exception unwinds (emit-internal.h; doc/PLAN-vir-eh.md E8) */
#include <array>
#include "emit-internal.h"
#include "frontend/cplusplus/print.h"

namespace cplusplus::emission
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
uint32_t CEmitter::filter_type(const ExceptionSpecification &allowed,
                               uint32_t i, TokenIndex at)
{
    QualifiedType t =
        QualifiedType::make(analysis.exception_type(allowed, i), cv_none);
    /* ([except.handle]/3: a type T& matches as one of T) */
    const struct Type &r = record(t);
    if (r.kind == Type::Kind::LvalueReference ||
        r.kind == Type::Kind::RvalueReference)
        t = r.operand;
    return exception_type_object(t.unqualified(), at);
}

} // namespace cplusplus::emission
