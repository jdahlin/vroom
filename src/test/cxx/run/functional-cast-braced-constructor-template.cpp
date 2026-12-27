// [expr.type.conv], [over.ics.list], [over.ics.rank]/3.3: Sub({key, lambda}),
// a function-style cast whose one argument is a braced list that only a
// constructor template converts (protobuf's io::Printer::Sub); the copy and
// move constructors both reach the same template, whose closure type is made
// again for each candidate
struct Str {
    Str(const char *s) : text(s) {}
    const char *text;
};

struct Sub {
    template <typename Value> Sub(Str k, Value &&v) : key(k.text)
    {
        result = v();
    }

    Sub with_suffix(int add) &&
    {
        result += add;
        return static_cast<Sub &&>(*this);
    }

    const char *key;
    int result;
};

int consume(Sub s)
{
    return s.result;
}

int main()
{
    int base = 40;
    int r = consume(Sub({"S", [&] { return base + 1; }}).with_suffix(1));
    if (r != 42)
        return 1;
    return 0;
}
