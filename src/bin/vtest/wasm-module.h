/* What a loader and a user see of a WebAssembly module, as text: one fact a line, sorted, so that
 * two modules that differ only in the order or the bytes of their contents read the same. */
#ifndef VCC_VTEST_WASM_MODULE_H
#define VCC_VTEST_WASM_MODULE_H

#include <stddef.h>
#include <stdint.h>

namespace vtest_suite
{

/* allocated; "malformed: WHY" when the bytes are no module */
char *wasm_module_describe(const uint8_t *bytes, size_t size);

} // namespace vtest_suite

#endif
