// [temp.res.general], [namespace.udir]: a using-directive appearing after a
// template definition does not pollute unqualified lookup during instantiation
// of that template.

namespace inner {
namespace detail {
constexpr int helper() { return 1; }
} // namespace detail

template <class T> struct Box {
    static constexpr int value = detail::helper();
};
} // namespace inner

namespace other {
namespace detail {
constexpr int helper() { return 2; }
} // namespace detail
} // namespace other

namespace inner {
using namespace other;
static_assert(Box<int>::value == 1);
} // namespace inner

int main() { return 0; }
