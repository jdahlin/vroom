/*
 * wasm-builtin-table.h: [impl.clang] the rows of frontend/wasm-builtins.h as
 * builtin functions, in order of the spellings.  Their BuiltinId is X86, as
 * of every one that is an instruction of the target.
 */
#pragma once

#include "frontend/sema2-builtins.h"
#include "frontend/wasm-builtins.h"

namespace cplusplus::sema2
{

/* the parameters of a signature: its types but the first (a digit or an
   asterisk begins a type of more letters) */
constexpr uint8_t signature_parameters(const char *signature)
{
    uint8_t types = 0;
    for (const char *at = signature; *at; at++)
        if (*at != '*' && *at != '^' && !(*at >= '0' && *at <= '9'))
            types++;
    return types - 1;
}

inline constexpr auto wasm_builtin_table = [] {
    std::array<BuiltinDescriptor, frontend::wasm_builtins.size()> table{};
    for (size_t row = 0; row < table.size(); row++) {
        const frontend::WasmBuiltin &from = frontend::wasm_builtins[row];
        const uint8_t count = signature_parameters(from.signature);
        table[row] = {.spelling = from.name,
                      .id = BuiltinId::X86,
                      .least = count,
                      .most = count,
                      .nothrow = true,
                      .signature = from.signature};
    }
    return table;
}();

} // namespace cplusplus::sema2
