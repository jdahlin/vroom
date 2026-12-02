/* [expr.cond]/5, [over.match.oper]/3.3: `c ? flag : "text"` where flag is a
   class with a conversion function to const char * and the third operand a
   string literal: the built-in candidate for the pointer type (V8's
   v8_flags.expose_gc_as ? ... : "gc"). */
struct Flag {
    const char *value;
    operator const char *() const { return value; }
};

static const char *pick(bool given, const Flag &f)
{
    return given ? f : "gc";
}

static const char *pick_reversed(bool given, const Flag &f)
{
    return given ? "gc" : f;
}

int main()
{
    Flag f{"custom"};
    const char *a = pick(true, f);
    const char *b = pick(false, f);
    const char *c = pick_reversed(true, f);
    const char *d = pick_reversed(false, f);
    if (a[0] != 'c' || a[1] != 'u' || b[0] != 'g' || b[1] != 'c')
        return 1;
    if (c[0] != 'g' || d[0] != 'c')
        return 2;
    return 0;
}
