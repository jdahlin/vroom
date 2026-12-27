// [temp.names]/3, /4: the < after a specialization's member is the operator,
// also when a class template elsewhere has the member's name (Boost.Phoenix's
// `value` beside Boost.Spirit's rank<T0>::value < rank<T1>::value)
template <class T> struct value {
    T held;
};
struct Other {
    template <class T> struct value {
    };
};
template <bool Test, class A, class B> struct Select {
    typedef A type;
};
template <class A, class B> struct Select<false, A, B> {
    typedef B type;
};
template <class T> struct Rank {
    static const int value = sizeof(T);
};
template <class A, class B> struct Higher {
    typedef typename Select<Rank<A>::value < Rank<B>::value, B, A>::type type;
    using other = Select<Rank<A>::value < 2, B, A>;
};
typedef Select<Rank<int>::value < 3, char, int> Known;

// the injected-class-name with arguments, named through an alias
template <class T> struct Base {
    static const int size = sizeof(T);
};
struct Derived : Base<char> {
};
template <class T> struct Holder {
    typedef Derived type;
};
typedef Holder<int>::type Alias;

int main()
{
    if (sizeof(Higher<char, int>::type) != 4)
        return 1;
    if (sizeof(Higher<char, int>::other::type) != 4)
        return 2;
    if (sizeof(Known::type) != 4)
        return 3;
    if (Alias::Base<int>::size != 4)
        return 4;
    return value<int>{0}.held;
}
