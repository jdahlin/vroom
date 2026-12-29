/* [basic.lval]/11: the accesses of an object through a glvalue of another type
   that a program may make, each in a loop where one of an unrelated type would
   be moved in front of the store: through char, unsigned char and std::byte, of
   the signed or unsigned type, of a union's member ([ext:gnu]) and
   of an object made in another's storage ([basic.life]). */
using size_t = decltype(sizeof 0);
inline void *operator new(size_t, void *at) noexcept
{
    return at;
}
namespace std
{
enum class byte : unsigned char {};
}
union Punned {
    float real;
    unsigned bits;
    struct {
        unsigned short half[2];
    } parts;
};

[[gnu::noinline]] static unsigned by_member(Punned *p, int n)
{
    unsigned sum = 0;
    for (int i = 0; i < n; i++) {
        p->real = static_cast<float>(i);
        sum += p->bits;
        sum ^= p->parts.half[1];
    }
    return sum;
}
[[gnu::noinline]] static unsigned written_out(int n)
{
    unsigned sum = 0;
    for (int i = 0; i < n; i++) {
        unsigned bits = __builtin_bit_cast(unsigned, static_cast<float>(i));
        sum += bits;
        sum ^= bits >> 16;
    }
    return sum;
}
template <class Byte>
[[gnu::noinline]] static unsigned by_byte(int *p, const Byte *at, int n)
{
    unsigned sum = 0;
    for (int i = 0; i < n; i++) {
        *p = i;
        sum += static_cast<unsigned>(at[0]);
    }
    return sum;
}
[[gnu::noinline]] static int by_sign(int *p, const unsigned *at, int n)
{
    int sum = 0;
    for (int i = 0; i < n; i++) {
        *p = i;
        sum += static_cast<int>(*at);
    }
    return sum;
}
/* (the read is through the pointer the store is: the bytes just written) */
[[gnu::noinline]] static double reused(void *storage, int n)
{
    double sum = 0;
    for (int i = 0; i < n; i++) {
        long *whole = new (storage) long(i);
        sum += static_cast<double>(*whole);
        double *real = new (storage) double(i * 0.5);
        sum += *real;
    }
    return sum;
}
struct Shape {
    virtual int sides() const { return 3; }
    int extra = 0;
};
struct Square : Shape {
    int sides() const override { return 4; }
};
[[gnu::noinline]] static int remade(void *storage, int n)
{
    int sum = 0;
    for (int i = 0; i < n; i++) {
        sum += (new (storage) Shape)->sides();
        sum += (new (storage) Square)->sides();
    }
    return sum;
}
int main()
{
    Punned p;
    if (by_member(&p, 9) != written_out(9))
        return 1;
    int word = 0;
    if (by_byte(&word, reinterpret_cast<const char *>(&word), 9) != 36 ||
        by_byte(&word, reinterpret_cast<const unsigned char *>(&word), 9) !=
            36 ||
        by_byte(&word, reinterpret_cast<const std::byte *>(&word), 9) != 36)
        return 2;
    if (by_sign(&word, reinterpret_cast<const unsigned *>(&word), 9) != 36)
        return 3;
    alignas(16) unsigned char storage[32];
    if (reused(storage, 9) != 54)
        return 4;
    if (remade(storage, 9) != 63)
        return 5;
    return 0;
}
