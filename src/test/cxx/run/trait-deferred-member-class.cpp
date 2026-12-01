// [temp.inst]/2: a type trait naming a deferred member class of a class
// template specialization whose argument is still being defined completes
// the member class.

template <class T, bool Trivial = __is_trivially_destructible(T)>
struct OptBase {
    static constexpr bool trivial = Trivial;
};

template <class T>
struct Optional : OptBase<T> {
    T value;
};

template <typename BaseT>
class Reducer {
 public:
    struct Pending {
        int x;
    };
    struct NonTrivial {
        int x;
        ~NonTrivial() {}
    };
    Optional<Pending> pending_;
    OptBase<NonTrivial> nontrivial_;
};

class Builder {
 public:
    Reducer<Builder> reducer_;
};

static_assert(Optional<Reducer<Builder>::Pending>::trivial);
static_assert(!OptBase<Reducer<Builder>::NonTrivial>::trivial);

int main()
{
    Builder b;
    b.reducer_.pending_.value.x = 42;
    return b.reducer_.pending_.value.x == 42 ? 0 : 1;
}
