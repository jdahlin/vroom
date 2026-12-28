//% skip when=arch:wasm32 why=assumes LP64 (a 64-bit long or pointer): with clang it passes for wasm64 and fails its own checks for wasm32
// [temp.friend]/1, [dcl.meaning]/1: a friend declaration naming a function
// template of a namespace by a qualified declarator, its parameters'
// types looked up in that namespace (abseil's MixingHashState)
namespace outer
{
inline namespace v1
{
namespace detail
{
struct Weak {
    int v;
};
template <typename H> H mix(H h, Weak w);

class State
{
    template <typename H> friend H outer::detail::mix(H, Weak);
    static const int secret = 40;
    int seed() const
    {
        return 2;
    }
};

template <typename H> H mix(H h, Weak w)
{
    State s;
    return h + static_cast<H>(w.v + State::secret + s.seed());
}
} // namespace detail
} // namespace v1
} // namespace outer

int main()
{
    outer::detail::Weak w{1};
    if (outer::detail::mix(1, w) != 44)
        return 1;
    if (outer::detail::mix(1L << 40, w) != (1L << 40) + 43)
        return 2;
    return 0;
}
