/* A member alias template of a specialization named through a member alias
   template's specialization, without `template`: the parser cannot tell
   which class the first one names, and the second '<' still begins a
   template-argument-list ([temp.names]/2, [temp.arg]/2: V8's
   JSAny::Without<Smi>::Without<HeapNumber>). */
extern "C" int printf(const char *, ...);

template <class A, class B> struct is_same {
    static constexpr bool value = false;
};
template <class A> struct is_same<A, A> {
    static constexpr bool value = true;
};
template <class A, class B>
constexpr bool is_same_v = is_same<A, B>::value;

struct Smi {};
struct HeapNumber {};
struct BigInt {};

template <class... T> struct Union;

template <class... T> struct List {};
template <class Done, class Out, class... T> struct Remove;
template <class... Done, class Out>
struct Remove<List<Done...>, Out> {
    using type = Union<Done...>;
};
template <class... Done, class Out, class... T>
struct Remove<List<Done...>, Out, Out, T...> {
    using type = Union<Done..., T...>;
};
template <class... Done, class Out, class Head, class... T>
struct Remove<List<Done...>, Out, Head, T...> {
    using type = typename Remove<List<Done..., Head>, Out, T...>::type;
};

template <class... T> struct Union {
    template <class U>
    using Without = typename Remove<List<>, U, T...>::type;
    static constexpr int size = sizeof...(T);
};

using Any = Union<Smi, HeapNumber, BigInt>;

static_assert(is_same_v<Any::Without<Smi>, Union<HeapNumber, BigInt>>);
static_assert(
    is_same_v<Any::Without<Smi>::Without<BigInt>, Union<HeapNumber>>);

template <class T> int size_of() { return T::size; }

int main()
{
    int total = size_of<Any::Without<Smi>>();
    total = total * 10 + size_of<Any::Without<Smi>::Without<BigInt>>();
    total = total * 10 + Any::Without<Smi>::Without<BigInt>::size;
    total = total * 10 +
            Any::Without<Smi>::Without<BigInt>::Without<HeapNumber>::size;
    printf("%d\n", total);
    return total % 251;
}
