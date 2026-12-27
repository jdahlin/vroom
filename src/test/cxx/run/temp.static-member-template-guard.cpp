/* [basic.start.dynamic]: an inline static data member template is defined in every
   translation unit that uses it and initialized once: its initialization has a
   guard variable, as that of any other inline variable.  [basic.link]/3.1: a
   variable template declared static at namespace scope is each unit's own */

int calls;
int next() { return ++calls; }

struct Plain {
    template <class T> static inline int in_class = next();
    template <class T> static int outside;
};
template <class T> int Plain::outside = next();

template <class T> struct Holder {
    template <class U> static inline int nested = next();
};

template <class T> inline int at_namespace_scope = next();
template <class T> static int internal = next();

int main()
{
    int sum = Plain::in_class<int> + Plain::outside<int> +
              Holder<int>::nested<char> + at_namespace_scope<int> +
              internal<int>;
    if (calls != 5 || sum != 15)
        return 1;
    return 0;
}
