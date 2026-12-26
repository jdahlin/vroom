/* [ext:gnu_attributes]: GCC's attributes after a bit-field's width, before its initializer, with
   their effect (packed, aligned), as clang takes them; and those that name a lock declared later in
   the class (Abseil's flags) */
extern "C" int printf(const char *, ...);
#define GUARDED_BY(x) __attribute__((guarded_by(x)))
struct __attribute__((capability("mutex"))) Mutex { int held; };

struct Plain { char c; int a : 30; int b : 3; };
struct Packed { char c; int a : 30 __attribute__((packed)); int b : 3 __attribute__((packed)); };
struct Before { char c; int a __attribute__((packed)) : 30; int b __attribute__((packed)) : 3; };
struct Both { char c; int a __attribute__((packed)) : 30 __attribute__((aligned(2))); };
struct Aligned { char c; int a : 3; int b : 3 __attribute__((aligned(8))); };
struct Unnamed { char c; int : 9 __attribute__((packed)); char d; };
struct Two { int a : 3 __attribute__((unused)) __attribute__((packed)), b : 4; };

class Flag {
public:
    unsigned char kind : 2;
    bool modified : 1 GUARDED_BY(guard());
    bool given : 1 GUARDED_BY(guard()) = true;
    int count : 4 GUARDED_BY(lock) = -3;
    Mutex *guard() const { return nullptr; }
    Mutex lock;
};
template <class T, int N> struct Of {
    char c;
    T value : N __attribute__((packed)) = 5;
    T rest : 2 GUARDED_BY(lock);
    Mutex lock;
};

template <class T> void show(const char *name, T filled)
{
    printf("%s %d %d:", name, static_cast<int>(sizeof(T)), static_cast<int>(alignof(T)));
    const unsigned char *bytes = reinterpret_cast<const unsigned char *>(&filled);
    for (unsigned i = 0; i < sizeof(T) && i < 12; i++)
        printf(" %02x", bytes[i]);
    printf("\n");
}
template <class T> T zeroed()
{
    T made;
    __builtin_memset(&made, 0, sizeof made);
    return made;
}
int main()
{
    Plain plain = zeroed<Plain>(); plain.a = -1; plain.b = 1; show("Plain", plain);
    Packed packed = zeroed<Packed>(); packed.a = -1; packed.b = 1; show("Packed", packed);
    Before before = zeroed<Before>(); before.a = -1; before.b = 1; show("Before", before);
    Both both = zeroed<Both>(); both.a = -1; show("Both", both);
    Aligned aligned = zeroed<Aligned>(); aligned.a = -1; aligned.b = 1; show("Aligned", aligned);
    Unnamed unnamed = zeroed<Unnamed>(); unnamed.d = 7; show("Unnamed", unnamed);
    Two two = zeroed<Two>(); two.a = 1; two.b = 2; show("Two", two);
    Flag flag;
    flag.modified = false;
    printf("%d %d %d\n", flag.modified, flag.given, flag.count);
    Of<int, 30> of;
    of.rest = 1;
    printf("%d %d %d\n", static_cast<int>(sizeof of), of.value, of.rest);
}
