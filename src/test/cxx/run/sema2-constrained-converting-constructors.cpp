/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.func.order]/6.4, [over.match.copy]: converting constructor templates
   that differ in their constraints alone are ordered by them */
template <class R> concept Lvalue = __is_lvalue_reference(R);
template <class R> concept Small = sizeof(R) <= 8;
template <unsigned long N, unsigned long M> concept Fits = N == M;

template <unsigned long N> struct View {
    template <class R, unsigned long M = N>
        requires(Small<R> && Fits<N, M>)
    constexpr explicit(N != M) View(R &&) : made(1)
    {
    }
    template <class R, unsigned long M = N>
        requires(Small<R> && Fits<N, M> && Lvalue<R>)
    constexpr explicit(N != M) View(R &&) : made(2)
    {
    }
    int made;
};

template <class R> concept Any = true;
struct Three {
    template <class R> Three(R &&) requires Any<R> : made(1) {}
    template <class R> Three(R &&) requires(Any<R> && Small<R>) : made(2) {}
    template <class R>
    Three(R &&) requires(Any<R> && Small<R> && Lvalue<R>) : made(3)
    {
    }
    int made;
};

static int taken(View<4> v) { return v.made; }
static int taken3(Three t) { return t.made; }

int main()
{
    int i = 0;
    if (taken(i) != 2 || taken(1) != 1)
        return 1;
    if (taken3(i) != 3 || taken3(1) != 2)
        return 2;
    return 0;
}
