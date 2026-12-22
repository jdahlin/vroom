/* [expr.static.cast]/2, /3, /11, /13, [expr.const.cast]/3, /4,
   [expr.reinterpret.cast]/4-/8, /11, [expr.cast]/4: the casts between
   pointers, references, classes of one hierarchy and integers. */
extern "C" int printf(const char *, ...);
struct First {
    int a = 1;
};
struct Second {
    int b = 2;
};
struct Both : First, Second {
    int c = 3;
};
struct Hidden : private First, private Second {
    int d = 4;
};
enum class Address : unsigned long long { none };
int twice(int n) { return 2 * n; }
int from_derived(Second &s) { return static_cast<Both &>(s).c; }
const int *null_address = (const int *)0;
char *fixed_address = (char *)0x1000;
int *minus_one = reinterpret_cast<int *>(-1);
int main()
{
    Both both;
    Second *second = static_cast<Second *>(&both);
    Both *back = static_cast<Both *>(second);
    printf("%d %d\n", second->b, back->c);
    Second *no_object = nullptr;
    printf("%d\n", static_cast<Both *>(no_object) == nullptr);
    printf("%d\n", from_derived(both));
    printf("%d\n", static_cast<const Second &>(both).b);
    printf("%d\n", ((Both &)*second).c);
    /* an inaccessible base, by the cast notation alone */
    Hidden hidden;
    printf("%d\n", ((Second *)&hidden)->b);
    printf("%d\n", ((Second &)hidden).b);
    /* const removed and added */
    const Both constant;
    const_cast<int &>(constant.c) = 7;
    int n = 5;
    const int *pointer = &n;
    *const_cast<int *>(pointer) = 6;
    *(int *)pointer += 1;
    printf("%d\n", n);
    ((Both *)static_cast<const Second *>(&both))->c = 8;
    printf("%d\n", both.c);
    /* through void and characters */
    void *raw = &n;
    printf("%d\n", *static_cast<int *>(raw));
    unsigned word = 0x01020304;
    printf("%d\n", *reinterpret_cast<unsigned char *>(&word));
    printf("%d\n", reinterpret_cast<unsigned char &>(word));
    (unsigned short &)word = 0;
    printf("%x\n", word);
    /* integers and addresses */
    unsigned long long bits = reinterpret_cast<unsigned long long>(&n);
    printf("%d\n", *reinterpret_cast<int *>(bits));
    printf("%d\n", *(int *)bits);
    printf("%d\n", reinterpret_cast<int *>(static_cast<Address>(bits)) == &n);
    printf("%d\n", reinterpret_cast<long long>(nullptr) == 0);
    printf("%lld\n", (long long)(char *)-1);
    printf("%d %llx %lld\n", null_address == nullptr,
           (unsigned long long)fixed_address, (long long)minus_one);
    /* functions */
    void *code = reinterpret_cast<void *>(&twice);
    printf("%d\n", reinterpret_cast<int (*)(int)>(code)(21));
    printf("%d\n", reinterpret_cast<int (&)(int)>(twice)(4));
    /* categories: an xvalue binds an rvalue reference */
    int &&moved = static_cast<int &&>(n);
    moved++;
    printf("%d\n", n);
    static_assert(__is_same(decltype(static_cast<int &&>(n)), int &&));
    static_assert(__is_same(decltype((const int &)n), const int &));
    static_assert(__is_same(decltype(static_cast<First &&>(both)), First &&));
    printf("%d %d\n", int(), bool());
    return static_cast<int>(static_cast<Address>(0) != Address());
}
