/* [over.call.object]/2, [over.match.viable]/3: a class with several
   conversion functions to pointers to function has a surrogate call
   function for each; the one whose parameter the argument converts to is
   the one called. */
struct Int { int v; };
struct Text { const char *s; };
static int by_int(Int &i) { return i.v; }
static int by_text(Text &t) { return t.s[0]; }
struct Callable {
    typedef int (*IntFn)(Int &);
    typedef int (*TextFn)(Text &);
    operator IntFn() const { return by_int; }
    operator TextFn() const { return by_text; }
};
int main()
{
    Callable c;
    Int i = {41};
    Text t = {"x"};
    if (c(i) != 41)
        return 1;
    if (c(t) != 'x')
        return 2;
    return 0;
}
