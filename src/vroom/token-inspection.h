/*
 * token-inspection.h: the preprocessor's tokens, looked at instead of compiled.
 *
 * Purpose: whether they are clang's (a file of `clang -E -P`), and a hash of
 * them that shows if a change to the lexer changed any.
 * Boundary: kinds and spellings; no spacing, and of places only the hash knows.
 */
#ifndef VCC_VROOM_TOKEN_INSPECTION_H
#define VCC_VROOM_TOKEN_INSPECTION_H

#include <string_view>

#include "frontend/pp/pp.h"
#include "vroom/inspection.h"

namespace vroom
{

/* the job is one of these */
[[nodiscard]] bool tokens_inspected(const TokenInspection &asked);

/* writes what was found to `listing`; false: a token differs, or the file it is
   compared with cannot be read */
[[nodiscard]] bool tokens_inspect(const TokenInspection &asked,
                                  std::string_view directory, pp::Context &unit,
                                  int listing);

} // namespace vroom
#endif
