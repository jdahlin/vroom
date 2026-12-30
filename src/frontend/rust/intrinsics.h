/*
 * intrinsics.h: the functions the prelude declares in
 * extern "intrinsic" { }, and core in extern "rust-intrinsic" { }, which the lowering writes in place (lower-calls.cpp).
 */
#ifndef VCC_FRONTEND_RUST_INTRINSICS_H
#define VCC_FRONTEND_RUST_INTRINSICS_H

namespace rust
{

/* their names: parse-items.cpp */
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
    OfFloat,   /* floor<T>: the prelude has one for each T, floorf32 */
    SameBytes, /* what is given as the result's type */
    OfQuad,    /* one of an f128 that the prelude has: quad_function */
    SizeOf,
    AlignOf,
    Length,      /* a slice's or str's */
    Data,        /* ... and its first element's address */
    MakeSlice,   /* one from the two */
    Reinterpret, /* ... of any size, where it is not run if they differ */
    Transmute,   /* a value's bytes as another type of the size */
    Offset,      /* a pointer some elements on */
    /* core's */
    SizeOfValue,
    AlignOfValue,
    TableSize, /* what a vtable says */
    TableAlign,
    Metadata,       /* what a pointer has beside its address */
    JoinPointer,    /* one of the two */
    ElementPointer, /* a slice's, by its number */
    Select,         /* the call for a run, not the one for a constant */
    CompareBytes,
    BytesEqual, /* of two values */
    ThreeWay,   /* an Ordering */
    ChecksOn,
    ChecksOverflow,
    /* a panic, if a T may not be: at all, of zeros, and of bytes that are 1 */
    AssertInhabited,
    AssertZeroValid,
    AssertFilledValid,
    Absolute, /* of a float */
    CallerLocation,
    Assembly,     /* asm!: its call has the text */
    FieldOffset,  /* of a type field_of! gives */
    StartList,    /* the arguments behind `...` */
    NextArgument, /* ... the next one */
    CatchUnwind,
    TheAllocator, /* the program's own, &'static A */
    NeedsDrop,
    TypeNumber,
    TypeName,
    StoreInBox, /* the value of a Box<MaybeUninit<T>>, and the box */
    DropInPlace,
    Distance, /* between two pointers, in elements */
    PointersEqual,
    PointersDiffer,
    Move, /* elements that may overlap */
    Fill, /* bytes */
    Load,
    Store,
    FirstOne, /* its bit's number */
    Discriminant,
    Nothing,
    Same, /* its argument */
    Trap,
    Divide, /* of what does not overflow, by what is not 0 */
    Remainder,
    ShiftLeft, /* by less than the type's bits */
    ShiftRight,
    Convert, /* a float to an integer that has it */
    SwapBytes,
    /* functions of the prelude */
    RotateLeft,
    RotateRight,
    SaturatingAdd,
    SaturatingSubtract,
    ReverseBits,
    Lesser, /* of two floats */
    Greater,
    /* core's atomics (lower-atomics.cpp) */
    AtomicLoad,
    AtomicStore,
    AtomicExchange,
    AtomicCompareExchange,
    AtomicAdd,
    AtomicSubtract,
    AtomicAnd,
    AtomicOr,
    AtomicXor,
    AtomicNand,
    AtomicLesser,
    AtomicGreater,
    AtomicFence,
    /* the bodies of derives, which go through a type's fields */
    EqualParts,
    CompareParts, /* PartialOrd */
    OrderParts,   /* Ord */
    CloneParts,
    FormatParts,
    /* an x86 instruction on vectors, which the function is named after
       (extern "x86", arch.cpp) */
    Instruction,
    Splat, /* 64 bits in each lane of a vector */
    LoadUnaligned,
    StoreUnaligned,
    /* every one of these stays, in order */
    LoadVolatile,
    StoreVolatile,
    LoadVolatileUnaligned,
    StoreVolatileUnaligned,
    VariantCount,
    MoveTo, /* Move, with where it goes first */
    Lanes,  /* core::intrinsics::simd's (Function::lanes) */
};

/* what one of core::intrinsics::simd does with its vectors, one lane after
   the other (lower-vectors.cpp) */
enum class OnLanes : uint8_t {
    Each, /* the lanes' own intrinsic, of each */
    And,
    Or,
    Xor,
    Negate,
    FunnelLeft, /* the high half of two lanes shifted as one */
    FunnelRight,
    Library, /* a function of C's library */
    Equal,   /* the comparisons: all bits set, or none */
    NotEqual,
    Less,
    LessEqual,
    Greater,
    GreaterEqual,
    Cast,
    Insert,
    Extract,
    Splat,
    Shuffle,
    Gather,
    Scatter,
    MaskedLoad,
    MaskedStore,
    Select,
    SelectBits, /* its mask is an integer or bytes, a bit for a lane */
    Bitmask,    /* ... which this one makes */
    OffsetEach, /* pointers */
    /* one value of all lanes */
    ReduceAdd,
    ReduceMultiply,
    ReduceLesser,
    ReduceGreater,
    ReduceAnd,
    ReduceOr,
    ReduceXor,
    ReduceAll, /* of a mask */
    ReduceAny
};

struct LaneIntrinsic {
    std::string_view name; /* after simd_ */
    OnLanes does;
    Intrinsic each = Intrinsic::None;
    const char *function = nullptr;
};

/* null: none that is known */
const LaneIntrinsic *lanes_named(std::string_view name);

/* the prelude's function that does what an intrinsic of an f128 is asked for;
   null: it has none */
const char *quad_function(std::string_view intrinsic);

} // namespace rust
#endif
