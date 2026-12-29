//% skip when=os:emscripten why=its hand-written constructors return nothing (a WebAssembly constructor returns its object)
/* cxx-run-flags: -std=c++20  -w */
/* cxx-run-requires: os!=windows */
/* (the Itanium ABI's functions and names) */
/* [abi:mangling-special-ctor-dtor]: a complete object of a class whose
   constructor and destructor another unit defines is made and destroyed by
   the C1 and D1 symbols: a library may export no C2 (std::filesystem::path's
   list has C1 alone).  Here C1 and D1 are all there is */
struct A {
    int v;
    A();
    A(const A &other);
    ~A();
};
struct Holder {
    A member;
};

int made, gone;

extern "C" void _ZN1AC1Ev(A *self)
{
    self->v = 1;
    ++made;
}
extern "C" void _ZN1AC1ERKS_(A *self, const A &other)
{
    self->v = other.v + 1;
    ++made;
}
extern "C" void _ZN1AD1Ev(A *self)
{
    gone += self->v;
}

int main()
{
    {
        A local;
        A copy = local;
        A array[2];
        Holder holder;
        Holder held = holder;
        A *allocated = new A;
        delete allocated;
        if (copy.v != 2 || held.member.v != 2)
            return 1;
    }
    return made != 7 || gone != 9;
}
