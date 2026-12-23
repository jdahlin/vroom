/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-requires: os!=windows */
/* sema2: [abi:x86-64-psabi] 3.1.2: an array of 16 bytes or more is 16
   aligned, unless its declaration asks for an alignment; the constant
   evaluator and the object emitted agree */
extern "C" int printf(const char *, ...);
char pad = 1;
char buf[32] = {1};
char pad2 = 1;
alignas(2) char two[32] = {1};
int numbers[4] = {1};
extern const char external[20] = {1};
static char internal[20] = {1};
inline char shared[20] = {1};
thread_local char per_thread[20] = {1};
template <class T> T each[20] = {1};
struct S {
    static inline char member[24] = {1};
};
#ifdef __x86_64__
static_assert(__builtin_is_aligned(buf, 16));
static_assert(__builtin_is_aligned(external, 16));
static_assert(__builtin_is_aligned(S::member, 16));
#endif
static_assert(__builtin_is_aligned(two, 2));
static_assert(__alignof__(buf) == 1);

static int low(const volatile void *p)
{
#ifdef __x86_64__
    return static_cast<int>(reinterpret_cast<__UINTPTR_TYPE__>(p) & 15);
#else
    return 0 * (p != nullptr);
#endif
}

int main()
{
    static char local[20] = {1};
    static thread_local char local_per_thread[20] = {1};
    char automatic[17] = {1};
    printf("%d %d %d %d %d %d\n", low(buf), low(numbers), low(external),
           low(internal), low(shared), low(per_thread));
    printf("%d %d %d %d %d\n", low(each<char>), low(S::member), low(local),
           low(local_per_thread), low(automatic));
    printf("%d\n", two[0] + pad + pad2);
}
