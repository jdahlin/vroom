// A class template specialization whose implicit default constructor is
// synthesized lazily (postponed) must be realized on demand when constant
// evaluation constructs an object of that specialization.

template <class T> struct holder {
    bool engaged = false;
    T value{};
};

template <class T> struct opt {
    holder<T> storage;
    constexpr opt() = default;
    constexpr bool has_value() const { return storage.engaged; }
    constexpr int get() const { return storage.value.x; }
};

struct handle {
    int x = 42;
};

static constexpr opt<handle> empty_opt{};

static_assert(!empty_opt.has_value());
static_assert(empty_opt.get() == 42);

int main()
{
    if (empty_opt.has_value())
        return 1;
    if (empty_opt.get() != 42)
        return 2;
    return 0;
}
