/* [dcl.type.decltype]/1: decltype of an unparenthesized function
   template-id is the type of the function it names, not a reference to it,
   also where the template has a pack that the arguments written fill (or
   leave empty, [temp.arg.explicit]/4). */
template <class A, class B> struct same { static constexpr bool value = false; };
template <class A> struct same<A, A> { static constexpr bool value = true; };

template <class T> int one(T t);
template <class T, class... Ts> int many(T t, Ts... ts) { return 1; }
template <class... Ts> int var_expr(Ts... ts);
template <class... Ts> auto a_function(Ts... ts) -> decltype(var_expr(ts...));
template <class T> using partial = decltype(a_function<int, T>);

static_assert(same<decltype(one<int>), int(int)>::value, "plain");
static_assert(same<decltype(many<int>), int(int)>::value, "empty pack");
static_assert(same<decltype(many<int, char, long>), int(int, char, long)>::value,
              "pack");
static_assert(same<partial<char>, int(int, char)>::value, "alias");

int main()
{
    auto q = many<int, char>;
    return q(1, 'c') == 1 ? 0 : 1;
}
