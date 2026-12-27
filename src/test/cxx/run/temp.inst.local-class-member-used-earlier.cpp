/* [temp.inst]: a member function of a function template's local class that an
   earlier member calls is instantiated with the function's body too: its type
   names the body's variables (Boost.LocalFunction in a template) */
template <class T> struct Wrapped {
    using type = T;
};
template <class T> Wrapped<T> wrap(T &);
template <class T> struct Result;
template <class R> struct Result<R (*)()> {
    using type = R;
};

template <class T> T total(T x)
{
    T factor = 10;
    T (*returns)() = nullptr;
    using Returns = typename decltype(wrap(returns))::type;
    using Factor = typename decltype(wrap(factor))::type;
    struct Types {
        using result = typename Result<Returns>::type;
    };
    struct Add {
        Factor bound;
        typename Types::result operator()(T n) { return body(n, 0); }
        typename Types::result body(T n, Factor before)
        {
            if (n > 0)
                return last(n) + before;
            return before;
        }
        static Factor last(T n) { return n; }
    };
    Add add{factor};
    return add(x) * add.bound;
}

int main() { return total(3) != 30 || total(2.5) != 25.0; }
