/* [lex.ext]/5: a string literal calls operator "" X(str, len) when the literal
   operator template of its suffix takes no string.  Boost.Histogram's and the
   library's literals together, and Boost.Asio's _buf */
template <char... digits> constexpr int operator""_x()
{
    return static_cast<int>(sizeof...(digits));
}
constexpr int operator""_x(const char *text, decltype(sizeof(0)) length)
{
    return text[0] + static_cast<int>(length) * 1000;
}

static_assert(123_x == 3);
static_assert("ab"_x == 'a' + 2000);

int main() { return 12_x + (""_x) - 2; }
