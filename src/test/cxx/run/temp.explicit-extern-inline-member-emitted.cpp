// [temp.explicit]/12: an explicit instantiation declaration does not stop the
// implicit instantiation of an inline function.  When optimizing, clang
// emits one where it is used (and inlines it): a plugin compiled against
// extern template SmallVectorBase<unsigned> (LLVM's Bye.so) must not need a
// size() the program never exported.  Base<unsigned>'s members are defined
// below, as another translation unit's explicit instantiation would.
extern "C" int printf(const char *, ...);

template <class T> struct Base {
    T n = 3;
    T size() const { return n; }
    T twice() const;
};
template <class T> T Base<T>::twice() const { return 2 * n; }
extern template struct Base<unsigned>;

unsigned use(const Base<unsigned> &b) { return b.size() + b.twice(); }

template struct Base<unsigned>;

int main()
{
    Base<unsigned> b;
    unsigned r = use(b);
    printf("%u\n", r);
    return r != 9;
}
