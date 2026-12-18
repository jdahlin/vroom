// Abseil absl/flags/reflection.cc: using alias of a nested type on a
// template-specialization alias inside a non-template class in C++17.
// EXPECT: pass
template <typename K, typename V>
struct Map {
    using iterator = int *;
    using const_iterator = const int *;
};

class Registry {
    using FlagMap = Map<int, int>;
    using FlagIterator = FlagMap::iterator;
    using FlagConstIterator = FlagMap::const_iterator;
    FlagIterator it = nullptr;
    FlagConstIterator cit = nullptr;
};

int main()
{
    Registry r;
    (void)r;
    return 0;
}
