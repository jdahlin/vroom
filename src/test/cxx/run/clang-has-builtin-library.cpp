/* [ext:clang_feature_checks]: a C library function is a builtin as in C, a
   GNU function with GNU's extensions alone; what only C has, and another
   target's, are not had */
#if !__has_builtin(memcpy) || !__has_builtin(strlen) || !__has_builtin(sqrtf)
#error a library function is a builtin
#endif
/* (Windows' target defines no __STRICT_ANSI__ in any mode) */
#if !defined(_WIN32) &&                                                        \
    (__has_builtin(strdup) == defined(__STRICT_ANSI__) ||                      \
     __has_builtin(alloca) == defined(__STRICT_ANSI__))
#error a GNU function is a builtin in the GNU modes
#endif
#if __has_builtin(__builtin_types_compatible_p)
#error only C has it
#endif
#if !defined(__aarch64__) &&                                                   \
    (__has_builtin(__dmb) || __has_builtin(__clear_cache) ||                   \
     __has_builtin(__builtin_arm_rbit) || __has_builtin(__builtin_sponentry))
#error an arm64 builtin elsewhere
#endif
#if defined(__aarch64__) &&                                                    \
    (!__has_builtin(__builtin_arm_rbit) || !__has_builtin(__clear_cache))
#error an arm64 builtin is not had
#endif
#if !__has_builtin(__builtin_bitreverse32) ||                                  \
    !__has_constexpr_builtin(__builtin_bitreverse32) ||                        \
    __has_constexpr_builtin(__builtin_arm_rbit) != defined(__aarch64__)
#error the evaluated builtins
#endif

/* an instruction of arm's is no other target's, also one that the front end
   has in a table of its own */
#if defined(__aarch64__) != __has_builtin(__builtin_arm_dmb) ||                \
    defined(__aarch64__) != __has_builtin(__builtin_arm_yield) ||              \
    defined(__aarch64__) != __has_builtin(__builtin_arm_rbit)
#error "arm's instructions"
#endif

int main()
{
}
