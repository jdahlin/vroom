// std: c++20
/* cxx-run-requires: os!=windows */
/* [basic.start.dynamic]/7: a use whose value is discarded is an odr-use, and
   initializes a thread_local variable as another does. */
static int made;
struct Counted {
    int member = 1;
    Counted() { made++; }
};

/* (each specialization's variable is initialized by itself, where a
   namespace's are all initialized together) */
template <int> struct Holder {
    static thread_local Counted object;
};
template <int N> thread_local Counted Holder<N>::object;
static thread_local Counted ordinary;

int main()
{
    (void)&Holder<0>::object;
    if (made != 1)
        return 1;
    (void)Holder<1>::object;
    if (made != 2)
        return 2;
    (void)Holder<2>::object.member;
    if (made != 3)
        return 3;
    (void)(Holder<3>::object, 0);
    if (made != 4)
        return 4;
    (void)&Holder<0>::object;
    if (made != 4)
        return 5;
    (void)sizeof(Holder<4>::object);
    if (made != 4)
        return 6;
    (void)&ordinary;
    return made == 5 ? 0 : 7;
}
