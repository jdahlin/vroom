// [temp.param]/4: a type-constraint naming a concept whose second parameter is
// a template parameter pack supplies an empty pack.

template <class T, class... Args>
concept HasTag = T::kTag == 1;

struct Good {
    static constexpr int kTag = 1;
};

template <HasTag T> int check() { return 42; }

int main() {
    if (check<Good>() != 42)
        return 1;
    return 0;
}
