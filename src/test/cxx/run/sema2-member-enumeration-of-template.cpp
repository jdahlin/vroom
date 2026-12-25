/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.dep.type]/9.2: a member enumeration of a class template is of the current instantiation: a type of it alone (Payload<int, Tag>) and a call with its enumerators are each specialization's */
template <class P, class L> struct Payload {
    P *p;
    L l;
    explicit Payload(L l) : p(nullptr), l(l) {}
    Payload(P *p, L l) : p(p), l(l) {}
};
template <class T, class U>
    requires(__is_enum(T) && sizeof(U) <= sizeof(T))
constexpr bool in_range(T v, U low, U high)
{
    return v >= low && v <= high;
}
template <class E> struct Side {
    E v[2];
    E &operator[](int i) { return v[i]; }
};
template <class T> class Set {
    enum Tag : unsigned char { single, empty, list };
    using Data = Payload<int, Tag>;
    Data data;

  public:
    Set() : data(empty) {}
    explicit Set(T *t) : data(t, single) {}
    void insert(T *t) { data = Data(t, list); }
    bool filled() const { return in_range(data.l, list, list) || data.l == single; }
};
template <class Next> struct Reducer : Next {
    enum class State { fresh, fixed };
    Side<State> states;
    void fix(Side<State> &s)
    {
        for (int i = 0; i < 2; i++)
            s[i] = State::fixed;
    }
    bool fixed() { fix(states); return states[1] == State::fixed; }
};
struct Bottom {};
int main()
{
    int x = 0;
    Set<int> none, one(&x);
    bool before = none.filled();
    none.insert(&x);
    Reducer<Bottom> r;
    return !(!before && none.filled() && one.filled() && r.fixed());
}
