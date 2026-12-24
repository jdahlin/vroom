// [expr.cast]/4: a cast to a reference to const is a static_cast, which binds a temporary, only where a conversion to the
// referenced type exists; otherwise it is a reinterpret_cast, and refers to the operand itself (Skia's pdf_never_embed.cpp).

enum class Color { Red = 7 };

static int first(const char (&text)[4]) { return text[0]; }

template <typename T> static bool refers_to(const T &reference, const void *object) {
    return static_cast<const void *>(&reference) == object;
}

int main() {
    const char *text = "abc";
    if (!refers_to((const char(&)[4])text, &text))
        return 1;
    if (first((const char(&)[4]) * text) != 'a')
        return 2;

    // no conversion from a pointer to an integer, nor from an int to a scoped enumeration
    if (!refers_to((const unsigned long &)text, &text))
        return 3;
    int seven = 7;
    if (!refers_to((const Color &)seven, &seven) || (const Color &)seven != Color::Red)
        return 4;
    if (!refers_to((const char(&&)[4])text, &text))
        return 5;

    int five[5] = {1, 2, 3, 4, 5};
    if (!refers_to((const int(&)[3])five, five) || !refers_to((const int(&)[5])five, five))
        return 7;

    // a conversion exists: a temporary with the converted value
    double half = 2.5;
    const int &converted = (const int &)half;
    if (refers_to(converted, &half) || converted != 2)
        return 6;
    return 0;
}
