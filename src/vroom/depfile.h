/*
 * depfile.h: what a compile read, as make's rule.
 *
 * Purpose: clang's text byte for byte, since build systems parse it.
 * Boundary: text only; which files there are is the preprocessor's to say.
 */
#ifndef VCC_VROOM_DEPFILE_H
#define VCC_VROOM_DEPFILE_H

#include <string_view>

#include "common/buffer.h"
#include "common/span.h"

namespace vroom
{

struct DependencyRule {
    common::VspanRange<const std::string_view> targets;
    common::VspanRange<const char *const> files; /* the source first */
    /* a rule without a recipe for each header: a deleted one stops no build */
    bool phony_targets = false;
};

void depfile_append(const DependencyRule &rule, common::Buffer &text);

} // namespace vroom
#endif
