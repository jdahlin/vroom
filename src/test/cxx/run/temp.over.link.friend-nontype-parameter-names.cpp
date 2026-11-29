// [temp.over.link]/6: template-heads are equivalent whatever their
// parameters are named, so the friend declaration of Just(U&&), whose
// non-type parameter's type names U, declares the template defined later
// with T (include/v8-maybe.h).
template <bool B> struct enable_if {};
template <> struct enable_if<true> { using type = void; };
template <bool B> using enable_if_t = typename enable_if<B>::type;
template <class T> inline constexpr bool is_lvalue = false;
template <class T> inline constexpr bool is_lvalue<T &> = true;

template <class T> class Maybe;
template <class T> Maybe<T> Just(const T &t);

template <class T> class Maybe
{
    explicit Maybe(const T &t) : value(t), moved(0) {}
    explicit Maybe(T &&t) : value(t), moved(1) {}
    T value;
    int moved;
    template <class U> friend Maybe<U> Just(const U &u);
    template <class U, enable_if_t<!is_lvalue<U>> *>
    friend Maybe<U> Just(U &&u);

  public:
    T get() const { return value; }
    int was_moved() const { return moved; }
};

template <class T> Maybe<T> Just(const T &t) { return Maybe<T>(t); }

template <class T, enable_if_t<!is_lvalue<T>> * = nullptr>
Maybe<T> Just(T &&t)
{
    return Maybe<T>(static_cast<T &&>(t));
}

int main()
{
    Maybe<int> m = Just<int>(3);
    return (m.get() - 3) + (m.was_moved() - 1);
}
