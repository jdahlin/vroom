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

/* the one that the others are held against is read, or computed, in front of the loop */
[[gnu::noinline]] static int overlapping(const Rect &one, const Rect *all, int count, float by)
{
    const float l0 = one.l * by, t0 = one.t * by;
    int found = 0;
    for (int i = 0; i < count; i++) {
        const float l = larger(l0, all[i].l), r = smaller(one.r, all[i].r),
                    t = larger(t0, all[i].t), b = smaller(one.b, all[i].b);
        found += l < r && t < b;
    }
    return found;
}

/* the store in the loop is to the one */
[[gnu::noinline]] static int shrinking(Rect *one, const Rect *all, int count)
{
    int found = 0;
    for (int i = 0; i < count; i++) {
        const float l = larger(one->l, all[i].l), r = smaller(one->r, all[i].r),
                    t = larger(one->t, all[i].t), b = smaller(one->b, all[i].b);
        found += l < r && t < b;
        one->b -= 1;
    }
    return found;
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
    const Rect many[] = {{0, 0, 4, 4},  {3, 3, 9, 9}, {4, 0, 9, 9},
                         {0, 4, 9, 9},  {-2, -2, 1, 1}, {1, __builtin_nanf(""), 9, 9},
                         {2, 2, 2, 9}};
    const Rect one = {0, 0, 4, 4}, whole = {-9, -9, 9, 9};
    if (overlapping(one, many, 7, 1) != 4 || overlapping(one, many, 0, 1) != 0)
        return 3;
    if (overlapping(whole, many, 5, 0.5f) != 5)
        return 4;
    Rect less = {0, 0, 4, 4};
    if (shrinking(&less, many, 5) != 1 || less.b != -1)
        return 5;
    return 0;
}
