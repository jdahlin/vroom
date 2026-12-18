// Protobuf src/google/protobuf/json/internal/unparser.cc: a variable template
// specialization (std::is_copy_constructible_v<UntypedMessage>) that fails
// while a class is incomplete should be retried once the class is complete
// instead of failing with "used by itself or failed before".
// EXPECT: pass
template <typename T>
constexpr bool is_copy_v = __is_constructible(T, const T &);

template <typename T>
struct Wrapper {
    template <typename U = T, bool = is_copy_v<U>>
    static int probe(int);
    template <typename U = T>
    static char probe(...);
};

struct S {
    S(const S &) = delete;
    static Wrapper<S> make() { return {}; }
};

static_assert(!is_copy_v<S>);

int main()
{
    return 0;
}
