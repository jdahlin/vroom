/* cxx-run-flags: -std=c++17 */
/* [temp.deduct.type]/8: B is deduced from noexcept(B) of a function type,
   whatever else the type names; renamed, the declaration is the same
   template's ([temp.over.link]/6) */
template <bool B> int probe(void (*)() noexcept(B));
template <bool C> int probe(void (*)() noexcept(C)) { return C; }

template <class> struct Match {
    static constexpr int value = -1;
};
template <auto B> struct Match<void (*)() noexcept(B)> {
    static constexpr int value = B;
};
static_assert(Match<void (*)() noexcept>::value == 1);
static_assert(Match<void (*)()>::value == 0);
static_assert(Match<int>::value == -1);

void quiet() noexcept {}
void loud() {}

int main()
{
    void (*pointer)() noexcept = quiet;
    if (probe(quiet) != 1 || probe(pointer) != 1)
        return 1;
    if (probe(loud) != 0)
        return 2;
    return 0;
}
