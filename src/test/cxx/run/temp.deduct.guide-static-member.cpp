/* [over.match.class.deduct]/1: the deduced class, its static member function used by the constructor */
template <class... S> struct Ref {
    static constexpr unsigned long helper() noexcept { int sizes[] = { sizeof(S)... }; return sizes[1]; }
    static constexpr unsigned long size = helper();
    constexpr Ref(const S &...s) noexcept {}
};
int main() { Ref q("abc", "defgh"); return 0; }
