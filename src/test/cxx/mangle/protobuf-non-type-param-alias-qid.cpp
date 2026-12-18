// Protobuf src/google/protobuf/json/internal/untyped_message.cc:
// absl::flat_hash_map<absl::string_view, const Field*>::try_emplace called
// with const std::string& triggers mangling a non-type template parameter's
// type through EnableIf<LifetimeBoundK<K, true>> whose alias body mentions
// Cond::value.
// EXPECT: pass
#include <type_traits>

template <typename Cond>
using EnableIf = std::enable_if_t<Cond::value, int>;

template <typename K, bool B, typename P = K *>
struct CondT : std::integral_constant<bool, B> {};

template <typename T>
struct Map {
    template <typename K = T, typename... Args,
              EnableIf<CondT<K, true>> = 0,
              std::enable_if_t<!std::is_same_v<K, int>, int> = 0>
    void try_emplace(const K &, Args &&...)
    {
    }
};

struct Field {};

void use(Map<const char *> &m, const Field *f)
{
    m.try_emplace("a", f);
}

int main()
{
    return 0;
}
