/* [over.match.class.deduct]/1: the deduced class alone is instantiated */
template <class... S> struct Ref {
    static_assert(sizeof...(S) == 2);
    constexpr Ref(const S &...s) noexcept {}
};
int main() { Ref q{"abc", "defgh"}; }
