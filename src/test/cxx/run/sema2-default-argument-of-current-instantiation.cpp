/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.inst]/2: a call in a class template of a member template whose
   default template argument names the class's parameter is the
   specialization's in each instantiation */
template <class T> struct Held {
    template <class U = T> int size(long)
    {
        return sizeof(U);
    }
    template <class U = T *> static int stars(long)
    {
        return sizeof(U);
    }
    template <int N = sizeof(T)> int count(long)
    {
        return N;
    }
    template <class U = T> U value(long)
    {
        return U(3);
    }
    template <class U = T> int passed(long, U more = U(2))
    {
        return more;
    }
    template <class... U> int many(long)
    {
        return sizeof...(U);
    }
    template <class U = T> static constexpr int width = sizeof(U);
    int read(Held &other)
    {
        return size(1L) + other.size(1L) + this->size(1L) + stars(1L) +
               count(1L) + value(1L) + passed(1L) + many<T, T>(1L) + width<>;
    }
};

int main()
{
    Held<char> small;
    Held<int> wide;
    int narrow = 3 + (int)sizeof(char *) + 1 + 3 + 2 + 2 + 1;
    int broad = 12 + (int)sizeof(int *) + 4 + 3 + 2 + 2 + 4;
    return small.read(small) - narrow + (wide.read(wide) - broad);
}
