/* cxx-run-flags: -std=c++20 -fsema2 */
/* a friend declaration of a constrained class template in a class template:
   its parameters are a level deeper, the same template all the same */
template <class T>
concept object = requires { sizeof(T); };
template <class T, class U>
concept same = __is_same(T, U);

template <class T, class U>
concept convertible = __is_constructible(U, T);

template <object It, convertible<It> S>
    requires(!same<It, S>)
class common;

template <object It, convertible<It> S>
    requires(!same<It, S>)
class common
{
    int secret = 7;

  public:
    template <object It2, convertible<It2> S2>
        requires(!same<It2, S2>)
    friend class common;

    template <class U> int read(const common<It, U> &o) const
    {
        return o.secret;
    }
};

template <object It> class counted
{
    int hidden = 9;

  public:
    template <object It2> friend class counted;
    template <class U> int read(const counted<U> &o) const { return o.hidden; }
};

int main()
{
    common<int, long> a;
    common<int, char> b;
    counted<int> c;
    counted<char> d;
    if (a.read(b) != 7)
        return 1;
    if (c.read(d) != 9)
        return 2;
    return 0;
}
