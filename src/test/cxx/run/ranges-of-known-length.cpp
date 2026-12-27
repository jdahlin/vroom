/* Loops over a range whose length a test has just found out: they are taken apart into rounds that
   read the bytes by constants (tested-values, unroll-branches).  Each byte decides, the lengths
   around the tested one do not match, and an empty range is equal to anything. */
template <class T, unsigned long N> struct Array {
    T items[N];
    constexpr unsigned long size() const
    {
        return N;
    }
    constexpr const T *begin() const
    {
        return items;
    }
};

/* std::equal */
template <class T>
static bool equal(const T *first, const T *last, const T *other)
{
    for (; first != last; ++first, (void)++other)
        if (!(*first == *other))
            return false;
    return true;
}

enum class Verb : unsigned char { Move, Line, Quad, Close };

static constexpr Array<Verb, 5> rectangle = {Verb::Move, Verb::Line, Verb::Line,
                                             Verb::Line, Verb::Close};

[[gnu::noinline]] static bool is_rectangle(const Verb *verbs,
                                           unsigned long count)
{
    return count == rectangle.size() &&
           equal(verbs, verbs + count, rectangle.begin());
}

/* backwards, and what the loop found is read behind it */
[[gnu::noinline]] static const int *last_of(const int *first, long count,
                                            int wanted)
{
    if (count != 3)
        return nullptr;
    const int *at = first + count;
    while (at != first) {
        at--;
        if (*at == wanted)
            return at;
    }
    return first + 100;
}

[[gnu::noinline]] static int sum_until(const int *first, const int *end,
                                       int stop)
{
    int sum = 0;
    if (end - first == 0)
        return -1;
    for (const int *at = first; at != end && *at != stop; ++at)
        sum += *at;
    return sum;
}

/* the number is used where it is known, where it is not, and behind both */
[[gnu::noinline]] static unsigned long numbers(unsigned long n, unsigned long m)
{
    unsigned long r = n * m;
    if (n == 7) {
        r += n * 10;
        if (m != 3)
            r += m + n;
        else
            r += (m << n) + n;
    } else {
        r += n;
    }
    return r + n;
}

/* 0.0 and -0.0 are equal, not the same */
[[gnu::noinline]] static float inverse(float x)
{
    if (x == 0.0f)
        return 1 / x;
    return x;
}

int main()
{
    Array<Verb, 6> verbs = {Verb::Move, Verb::Line,  Verb::Line,
                            Verb::Line, Verb::Close, Verb::Move};
    for (unsigned long count = 0; count < 7; count++)
        if (is_rectangle(verbs.begin(), count) != (count == 5))
            return 1;
    for (unsigned i = 0; i < 6; i++) {
        Array<Verb, 6> other = verbs;
        other.items[i] = Verb::Quad;
        if (is_rectangle(other.begin(), 5) != (i == 5))
            return 2;
    }

    const int three[] = {4, 5, 4, 9};
    if (last_of(three, 3, 4) != three + 2 ||
        last_of(three, 3, 5) != three + 1 ||
        last_of(three, 3, 9) != three + 100 || last_of(three, 4, 9))
        return 3;
    if (sum_until(three, three + 4, 9) != 13 ||
        sum_until(three, three + 3, 1) != 13 ||
        sum_until(three, three, 1) != -1)
        return 4;

    if (numbers(7, 2) != 14 + 70 + 9 + 7 ||
        numbers(7, 3) != 21 + 70 + 384 + 7 + 7 || numbers(6, 3) != 18 + 6 + 6)
        return 5;
    if (inverse(0.0f) != __builtin_inff() ||
        inverse(-0.0f) != -__builtin_inff())
        return 6;
    return 0;
}
