/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-requires: os!=windows */
// [abi:class-types] III: a virtual base is placed where none of its empty subobjects is at the offset of another
// of the same type, one in a member included (it was placed over the member's).
struct alignas(16) E {
};
struct F : E {
};
struct G : E, F {
};
struct H : virtual G {
};
struct X : H {
    F m;
};
static_assert(sizeof(X) == 64);

struct Small {
};
struct Base : Small {
};
struct Holder : virtual Base {
    Small first;
};

int main()
{
    X x;
    G *g = &x;
    Holder holder;
    Small *shared = static_cast<Base *>(&holder);
    if (static_cast<void *>(static_cast<E *>(static_cast<F *>(g))) == static_cast<void *>(static_cast<E *>(&x.m)))
        return 1;
    return shared == &holder.first;
}
