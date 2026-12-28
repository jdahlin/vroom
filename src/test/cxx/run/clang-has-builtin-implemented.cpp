/* [ext:clang_feature_checks]: __has_builtin says yes to a builtin the front
   end implements, and no to another target's (Qt's qYieldCpu calls __yield
   where it is had) */
#if !__has_builtin(__builtin_bswap32) || !__has_builtin(__builtin_alloca) ||   \
    !__has_builtin(__builtin_abs)
#error an implemented builtin is not had
#endif
#if defined(__x86_64__) &&                                                     \
    (__has_builtin(__yield) || __has_builtin(__dmb) ||                         \
     __has_builtin(__builtin_arm_rbit))
#error an arm builtin on x86-64
#endif
#if defined(__aarch64__) && !__has_builtin(__yield)
#error __yield is an arm builtin
#endif
#if defined(__x86_64__) &&                                                     \
    (!__has_builtin(__builtin_ia32_pause) ||                                   \
     !__has_builtin(__builtin_ia32_movmskpd))
#error an implemented instruction is not had
#endif
#if defined(__x86_64__) && !defined(__AVX2__) &&                               \
    __has_builtin(__builtin_ia32_pmovmskb256)
#error a builtin of a feature the target has not
#endif
#if defined(__x86_64__) &&                                                     \
    (__has_builtin(__builtin_ia32_nothing) ||                                  \
     __has_builtin(__builtin_ia32_xbegin) != defined(__RTM__))
#error an unknown builtin, or one of a feature the target has not
#endif
#if !defined(__x86_64__) && __has_builtin(__builtin_ia32_pause)
#error an x86-64 builtin elsewhere
#endif
#if __has_builtin(__builtin_no_such_thing)
#error an unknown builtin
#endif

int main()
{
    int *p = static_cast<int *>(__builtin_alloca(sizeof(int)));
    *p = __builtin_abs(-3);
    return __builtin_bswap32(0x01020304U) == 0x04030201U && *p == 3 ? 0 : 1;
}
