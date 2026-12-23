/* cxx-run-flags: -std=c++20 -fsema2 */
/* [class.copy.assign]/10: an implicit assignment operator that is not constexpr is no error; only one declared constexpr and defaulted is, before C++23 */
template <class T> struct Indirect {
    int *location;
    Indirect() : location(nullptr) {}
    template <class S>
    Indirect(Indirect<S> s)
        requires(sizeof(S) == 4)
        : location(s.location)
    {
    }
};
template <class T> class Handle {
  public:
    Handle() = default;
    explicit Handle(int *p) { h.location = p; }
    int read() const { return *h.location; }

  private:
    Indirect<T> h;
};
template <class T> T &&value_of();
/* declares the operator while the class around T is not complete */
template <class T, class = decltype(value_of<T &>() = value_of<const T &>()),
          class = decltype(value_of<T &>() = value_of<T>())>
struct Assignable {
};
template <class T> struct Maybe : Assignable<T> {
    union {
        char none;
        T value;
    };
    bool engaged;
    constexpr Maybe() : none(), engaged(false) {}
    template <class U = T>
    Maybe &operator=(U &&u)
        requires(__is_constructible(T, U) && __is_assignable(T &, U))
    {
        value = static_cast<U &&>(u);
        engaged = true;
        return *this;
    }
};
class Visitor {
  public:
    int visit(int *p)
    {
        if (!error.engaged)
            error = Error{1, Handle<int>(p)};
        return error.value.id + error.value.name.read();
    }

  private:
    struct Error {
        int id;
        Handle<int> name;
    };
    Maybe<Error> error;
};
int main()
{
    int i = 4;
    Visitor v;
    return v.visit(&i) != 5;
}
