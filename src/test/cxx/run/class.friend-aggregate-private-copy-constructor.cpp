/* [class.friend]/2: the implicit members of an aggregate that is a friend
   of a base or member's class call that class's private constructors and
   destructor (BoringSSL's X509Pubkey : X509_pubkey_st) */
class Counted {
    int v = 1;
    Counted(const Counted &o) : v(o.v + 1) {}
    friend struct Copies;

public:
    Counted() = default;
    int get() const { return v; }
};
struct Copies : Counted {};

class Opaque {
    Opaque() = default;
    ~Opaque() = default;
    Opaque(const Opaque &) = delete;
    Opaque &operator=(const Opaque &) = delete;
    friend struct Key;
};
struct Key : Opaque {
    int bits = 128;
};
static_assert(!__is_constructible(Key, const Key &));

int main() {
    Copies a;
    Copies b = a;
    return b.get() - 2;
}
