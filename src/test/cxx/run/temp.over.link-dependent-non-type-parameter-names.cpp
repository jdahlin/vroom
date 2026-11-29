/* [temp.over.link]/5, /7: two declarations of a function template are
   equivalent when their template-heads differ only in the parameters'
   names, here in a non-type parameter's dependent type: the friend is the
   template defined after the class (v8::Maybe's Just) */
extern "C" int printf(const char *, ...);

template <bool B, class T = void> struct enable_if {
    using type = T;
};
template <class T> struct enable_if<false, T> {
};
template <class T> struct is_reference {
    static constexpr bool value = false;
};
template <class T> struct is_reference<T &> {
    static constexpr bool value = true;
};

template <class T> class Maybe
{
  public:
    T get() const { return value; }

  private:
    explicit Maybe(const T &t) : value(t) {}
    explicit Maybe(T &&t) : value(static_cast<T &&>(t) + 100) {}
    T value;

    template <class U> friend Maybe<U> Just(const U &u);
    template <class U,
              typename enable_if<!is_reference<U>::value>::type *>
    friend Maybe<U> Just(U &&u);
};

template <class T> inline Maybe<T> Just(const T &t) { return Maybe<T>(t); }

template <class T,
          typename enable_if<!is_reference<T>::value>::type * = nullptr>
inline Maybe<T> Just(T &&t)
{
    return Maybe<T>(static_cast<T &&>(t));
}

int main()
{
    printf("%d %ld\n", Just(2).get(), Just<long>(3).get());
    return 0;
}
