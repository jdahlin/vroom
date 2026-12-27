/* [temp.dep.expr]/3, [dcl.init.aggr]/9: sizeof of a class template's static
   member array, whose bound its initializer gives: a constant of each
   specialization.  Boost.Unordered's prime_fmod_size */
template <class = void> struct Primes {
    constexpr static int sizes[] = {13, 29, 53, 97};
    constexpr static unsigned long count = sizeof(sizes) / sizeof(sizes[0]);
    static constexpr unsigned long length()
    {
        return sizeof(sizes) / sizeof(sizes[0]);
    }
    template <class U> static constexpr unsigned long times()
    {
        return sizeof(sizes) / sizeof(sizes[0]) * sizeof(U);
    }
};

static_assert(Primes<>::count == 4);
static_assert(Primes<>::times<char>() == 4);

int main()
{
    unsigned long n = Primes<int>::length();
    int sum = 0;
    for (unsigned long i = 0; i < n; i++)
        sum += Primes<int>::sizes[i];
    return static_cast<int>(n) * 48 - sum;
}
