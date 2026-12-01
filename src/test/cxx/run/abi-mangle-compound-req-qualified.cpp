// [abi:expressions]: a compound requirement with a qualified type-constraint
// carrying template arguments (such as -> std::convertible_to<size_t>).

namespace std {
inline namespace __1 {
template <typename From, typename To>
concept convertible_to = true;
}
}

template <typename T>
  requires requires(const T& t) {
    { t.hash_value() } -> std::convertible_to<unsigned long>;
  }
unsigned long hash_value(const T& v) {
    return v.hash_value();
}

struct Item {
    unsigned long x;
    unsigned long hash_value() const { return x; }
};

int main() {
    Item i{42};
    return hash_value(i) == 42 ? 0 : 1;
}
