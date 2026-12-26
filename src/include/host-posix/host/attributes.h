#ifndef VCC_HOST_ATTRIBUTES_H
#define VCC_HOST_ATTRIBUTES_H
/*
 * The compiler attributes of vcc's own declarations, for the host's compiler
 * (clang and gcc): common/attributes.h is the interface, this is one of its
 * two implementations (include/host-windows/host/attributes.h is the other).
 * An attribute a host cannot express is empty.
 */
/* an empty member takes no room */
#define VNO_UNIQUE_ADDRESS [[no_unique_address]]
#define VNOINLINE __attribute__((noinline))
#define VALWAYS_INLINE __attribute__((always_inline))
#define VCOLD __attribute__((cold))
#define VHIDDEN __attribute__((visibility("hidden")))
#define VCODE_ALIGN64 __attribute__((code_align(64)))
#define VNORETURN __attribute__((noreturn))
#define VUNUSED __attribute__((unused))
#define VFORMAT(fmt, args) __attribute__((format(printf, fmt, args)))
#define VUSE __attribute__((warn_unused_result))
/* the result refers into *this (clang's lifetime analysis; g++ 15 has none) */
#if defined(__clang__)
#define VLIFETIMEBOUND [[clang::lifetimebound]]
#else
#define VLIFETIMEBOUND
#endif
#define VNONNULL(...) __attribute__((nonnull(__VA_ARGS__)))
#define VNONNULL_ALL __attribute__((nonnull))
#define VRETNONNULL __attribute__((returns_nonnull))
#endif
