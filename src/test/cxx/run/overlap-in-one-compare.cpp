/* Two chained float compares made as one of two lanes (pair-compares) decide as the two do: with
   NaN, infinity, both zeros and equal sides. */
struct Rect {
    float l, t, r, b;
};

static float larger(float a, float b)
{
    return a < b ? b : a;
}
static float smaller(float a, float b)
{
    return b < a ? b : a;
}

/* `Number` is float, or a volatile one whose loads and compares stay as written */
template <class Number> [[gnu::noinline]] static int overlap(const Rect &x, const Rect &y)
{
    const Number l = larger(x.l, y.l), r = smaller(x.r, y.r), t = larger(x.t, y.t),
                 b = smaller(x.b, y.b);
    if (l < r && t < b)
        return 7;
    return 3;
}

template <class Number> [[gnu::noinline]] static int apart(const Rect &x, const Rect &y)
{
    const Number l = larger(x.l, y.l), r = smaller(x.r, y.r), t = larger(x.t, y.t),
                 b = smaller(x.b, y.b);
    if (l >= r || t >= b)
        return 7;
    return 3;
}

int main()
{
    const float side[] = {-1.0f, -0.0f, 0.0f, 2.0f, __builtin_inff(), __builtin_nanf("")};
    const Rect fixed[] = {{0, 0, 1, 1}, {-0.0f, -5, 3, 0}, {1, __builtin_nanf(""), 9, 9}};
    for (const Rect &y : fixed)
        for (float l : side)
            for (float t : side)
                for (float r : side)
                    for (float b : side) {
                        const Rect x = {l, t, r, b};
                        if (overlap<float>(x, y) != overlap<volatile float>(x, y))
                            return 1;
                        if (apart<float>(x, y) != apart<volatile float>(x, y))
                            return 2;
                    }
    return 0;
}
