/*
 * Registers the C keyword names (keywords.h) with the identifier interner at
 * start-up, so that they take ids 1..KwEnd - 1 in order in every tool that
 * links the interner.
 */
#include <array>
#include <stddef.h>

#include "common/startup.h"
#include "port/intern.h"
#include "frontend/lex/keywords.h"

namespace cc
{

static constexpr auto vkeyword_names = std::to_array<const char *>({
#define X(k) #k,
    KEYWORDS(X)
#undef X
        "__VA_ARGS__",
    "__VA_OPT__",
});

static void vkeyword_register();
static common::AtStartup vkeyword_register_startup{vkeyword_register};

static void vkeyword_register()
{
    port::intern_preset(vkeyword_names.data(), vkeyword_names.size());
}

} // namespace cc
