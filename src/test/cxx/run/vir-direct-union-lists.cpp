/* aggregate initialization of a union: the first or the designated member
   ([dcl.init.aggr]/19) */
union U {
    char c;
    long l;
};
__attribute__((noinline)) long first(char c)
{
    U u = {c};
    return u.l & 0xff;
}
__attribute__((noinline)) long named(long v)
{
    U u = {.l = v};
    return u.l;
}
int main()
{
    return first('a') != 'a' || named(70000) != 70000;
}
