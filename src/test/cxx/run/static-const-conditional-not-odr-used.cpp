/* [basic.def.odr]/5: the operands of a glvalue conditional are potential
   results; read, a static const member with only an in-class initializer
   is not odr-used (no definition to link: V8's unibrow::Utf8::kBadChar) */
struct Chars {
    static const unsigned kBad = 0xFFFD;
    static const int kZero = 27;
    static unsigned pick(unsigned c, int ok)
    {
        if (ok)
            return c;
        return kBad;
    }
    static unsigned choose(unsigned c, int ok) { return ok ? c : kBad; }
    static int hash(int h) { return h == 0 ? kZero : h; }
};

int main()
{
    if (Chars::choose(7, 1) != 7 || Chars::choose(7, 0) != 0xFFFD)
        return 1;
    if (Chars::hash(0) != 27 || Chars::hash(5) != 5)
        return 2;
    return Chars::pick(1, 0) == 0xFFFD ? 0 : 3;
}
