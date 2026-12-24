/*
 * intrinsics.h: the functions the prelude declares in
 * extern "intrinsic" { } and the lowering writes in place (lower-calls.cpp).
 */
#ifndef VCC_FRONTEND_RUST_INTRINSICS_H
#define VCC_FRONTEND_RUST_INTRINSICS_H

#include <stdint.h>

namespace rust
{

/* in the order of parse-items.cpp's names */
enum class Intrinsic : uint8_t {
    None,
    WrappingAdd,
    WrappingSubtract,
    WrappingMultiply,
    AddOverflows,
    SubtractOverflows,
    MultiplyOverflows,
    CountOnes,
    LeadingZeros,
    TrailingZeros,
    SquareRoot,
    SizeOf,
    AlignOf,
    Length,    /* a slice's or str's */
    Data,      /* ... and its first element's address */
    MakeSlice, /* one from the two */
    Transmute, /* a value's bytes as another type of the size */
    Offset,    /* a pointer some elements on */
    /* the bodies of derives, which go through a type's fields */
    EqualParts,
    CloneParts,
    FormatParts,
    Count,
};

} // namespace rust
#endif
