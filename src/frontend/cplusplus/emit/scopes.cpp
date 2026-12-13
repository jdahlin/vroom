/* scopes.cpp: scopes: the destruction of objects, element loops, constructed flags, temporaries constructed (emit-internal.h) */
#include <array>
#include "emit-internal.h"

namespace cplusplus::emission
{

/* for (i = 0; i < count; i++) body, or reverse for (i = count; i-- > 0;)
   body; count a constant or a variable */
uint32_t CEmitter::counted_loop(uint32_t i, cc::AstQualifiedType t,
                                uint32_t count, bool reverse, uint32_t body)
{
    cc::AstQualifiedType truth = cc::ast_builder_type_basic(cc::AstTypeInt);
    auto index = [&] { return c_variable(c, i, t); };
    uint32_t zero = cc::ast_builder_integer(c, t, 0);
    uint32_t init = 0, cond = 0, step = 0;
    if (reverse) {
        init = assign(t, index(), count);
        cond = make(cc::AstNodeBinary, truth,
                    make(cc::AstNodePostDecrement, t, index(), 0, 0, 0, 0),
                    zero, 0, lex::LexTokenGreater, 0);
    } else {
        init = assign(t, index(), zero);
        cond = make(cc::AstNodeBinary, truth, index(), count, 0,
                    lex::LexTokenLess, 0);
        step = make(cc::AstNodePostIncrement, t, index(), 0, 0, 0, 0);
    }
    std::array<uint32_t, 2> step_body = {step, body};
    return cc::ast_builder_node(
        c, cc::AstNodeFor, void_type, c_statement(c, init), cond,
        cc::ast_builder_list(c, step_body.data(), 2), 0, 0);
}

} // namespace cplusplus::emission
