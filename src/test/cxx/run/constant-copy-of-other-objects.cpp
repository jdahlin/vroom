/* [expr.const], [impl.clang]: a memcpy or memmove from the storage of objects
   of another type is no constant, and an initializer that has one is evaluated
   at run time; a void * is a pointer to the objects it designates */
extern "C" int printf(const char *, ...);

struct Bytes {
    unsigned char held[8];
    constexpr Bytes(const unsigned char *from, unsigned n) : held{}
    {
        __builtin_memmove(held, from, n);
    }
};
struct Of {
    unsigned char held[8];
    constexpr Of(const void *from, unsigned n) : held{}
    {
        __builtin_memcpy(held, from, n);
    }
};
struct To {
    int size;
    constexpr To(void *to, const char *from, int n) : size(n)
    {
        __builtin_memmove(to, from, n);
    }
};

char text[8] = "hijklmn";
struct Words {
    int w[2];
};
const Words words{{1, 2}};
char out[8];

static const Bytes literal(reinterpret_cast<const unsigned char *>("abcdefg"),
                           8);
static const Bytes array(reinterpret_cast<const unsigned char *>(text), 8);
static const Bytes object(reinterpret_cast<const unsigned char *>(&words), 8);
static const Of of("opqrstu", 8);
static const To to(out, "vwxyz", 6);

constexpr int through_void()
{
    unsigned char a[3]{}, b[3]{1, 2, 3};
    __builtin_memcpy(static_cast<void *>(a), static_cast<void *>(b), 3);
    Words from{{4, 5}}, into{};
    __builtin_memmove(static_cast<void *>(&into), &from, sizeof from);
    return a[1] * 100 + into.w[0] * 10 + into.w[1];
}
static_assert(through_void() == 245);
constexpr unsigned char bytes[8] = "of same";
constexpr Of same(bytes, 8);
static_assert(same.held[3] == 's');

int main()
{
    static const Bytes local(reinterpret_cast<const unsigned char *>("local"),
                             6);
    printf("%s %s %d %s %s %d %s\n", literal.held, array.held, object.held[0],
           of.held, out, to.size, local.held);
}
