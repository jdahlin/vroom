/*
 * stability.h: #[stable] and #[unstable], which the library says of its items:
 * what is not stable is for a crate that asks for its feature.
 *
 * An item without either is as unstable as what it is in.
 */
#ifndef VCC_FRONTEND_RUST_STABILITY_H
#define VCC_FRONTEND_RUST_STABILITY_H

#include "syntax.h"

namespace rust
{

struct Stability {
    /* what has to be asked for; null: it is stable */
    Name feature;
    /* ... or this one, which it was a part of */
    Name implied_by;
    /* #[rustc_allowed_through_unstable_modules] */
    bool is_allowed_through = false;
};

/* #[deprecated(note = "...")] on an item: what is in it is so, too */
struct DeprecatedRange {
    uint32_t expansion = 0;
    uint32_t from = 0, to = 0;
    Name note; /* or null */
};

/* the attribute's item, from its first token to its last */
struct StableRange {
    uint32_t expansion = 0;
    uint32_t from = 0, to = 0;
    Stability is;
    /* 1 + the index of the range before this one, in their order, that may have
       a place this one has not: those between end before it does.  0: none */
    uint32_t around = 0;
};

} // namespace rust

#endif
