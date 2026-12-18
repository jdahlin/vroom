/* A constant object of a class with an unnamed bit-field is static data:
   it holds its value before any dynamic initialization runs. */
struct H {
    unsigned a;
    unsigned : 20;
    unsigned b;
    constexpr H(unsigned a, unsigned b) : a(a), b(b) {}
};
struct Early {
    bool ok;
    Early();
};
static Early early;
extern const H h;
Early::Early() : ok(h.a == 1 && h.b == 2) {}
const H h(1, 2);
int main() { return !early.ok; }
