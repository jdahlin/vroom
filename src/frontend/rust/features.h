/*
 * features.h: the instruction sets that #[target_feature] names
 * (reference.attributes.codegen.target_feature), as a set of bits.
 */
#ifndef VCC_FRONTEND_RUST_FEATURES_H
#define VCC_FRONTEND_RUST_FEATURES_H

#include <stdint.h>

#include <string_view>

#include "frontend/cplusplus/owned.h"

namespace rust
{

using Features = uint64_t;

/* what `name` stands for with all it implies; 0: the CPU has no such one */
Features feature_named(std::string_view name, bool is_arm);
/* those that every function of the target has */
Features common_features(bool is_arm);
/* C's names of them for x86-64, a comma between two */
void write_features(Features of, cplusplus::OwnedArray<char> &out);

} // namespace rust
#endif
