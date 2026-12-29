// The value a loop carries from the round before is the counter itself: with two vectors a trip, the
// next trip starts from the last lane of the second.  Returns 0.

template <class T>
__attribute__((noinline)) T previous(T *to, T first, int n)
{
    T before = first;

    for (int i = 0; i < n; i++) {
        to[i] = before;
        before = static_cast<T>(i);
    }
    return before;
}

template <class T>
__attribute__((noinline)) T previous_down(T *to, T first, int n)
{
    T before = first;

    for (int i = n - 1; i >= 0; i--) {
        to[i] = before;
        before = static_cast<T>(i);
    }
    return before;
}

template <class T> int wrong()
{
    T to[70];

    for (int n = 0; n < 70; n++) {
        const T last = previous<T>(to, 77, n);
        for (int i = 1; i < n; i++)
            if (to[i] != static_cast<T>(i - 1))
                return 1;
        if (n && (to[0] != 77 || last != static_cast<T>(n - 1)))
            return 2;
        const T first = previous_down<T>(to, 77, n);
        for (int i = 0; i + 1 < n; i++)
            if (to[i] != static_cast<T>(i + 1))
                return 3;
        if (n && (to[n - 1] != 77 || first != 0))
            return 4;
    }
    return 0;
}

int main()
{
    if (const int at = wrong<int>())
        return at;
    if (const int at = wrong<long>())
        return 10 + at;
    return 0;
}
