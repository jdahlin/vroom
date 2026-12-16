/* [dcl.init.aggr]/1.1: a class whose only move constructor is the implicit one it gets from a member with a
   defaulted move constructor has no user-declared constructor: still an aggregate (fmt's format_handler,
   whose buffered_context member has context(context &&) = default) */
struct Args {
    int n;
};
struct Context {
    Context(int out, Args args) : o(out), a(args.n) {}
    Context(Context &&) = default;
    Context(const Context &) = delete;
    int o;
    int a;
};
struct Handler {
    int parse;
    Context ctx;
};
static_assert(__is_aggregate(Handler));
int main()
{
    Handler h{1, {2, Args{3}}};
    Handler g = Handler{4, {5, Args{6}}};
    if (h.ctx.o != 2 || h.ctx.a != 3)
        return 1;
    if (g.parse != 4 || g.ctx.a != 6)
        return 2;
    return 0;
}
