/* Which functions -fstack-protector* guards with a canary, asked of a function as it is lowered. */
#pragma once

#include "vir/vir.h"

namespace vir
{

/* the driver's -fstack-protector, -strong and -all, by their numbers */
enum class StackProtector : uint8_t { None, Buffers, Strong, All };

bool needs_canary(const vir::Function *f, vir::StackProtector level);

} // namespace vir
