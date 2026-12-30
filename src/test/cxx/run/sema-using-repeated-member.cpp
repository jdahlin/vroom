// Using-declarations of two bases that name the same member functions: the
// second introduces what the first did, and no member is declared twice
// (flang's ResolveNamesVisitor, whose visitors all bring in Post).
extern "C" int printf(const char *, ...);

struct Implicit {
    int post(int) { return 1; }
    int post(char) { return 2; }
};
struct Scopes : Implicit {
    using Implicit::post;
    int post(long) { return 3; }
};
struct Resolver : Scopes {
    using Scopes::post;
    using Implicit::post;
    int post(short) { return 5; }
};
int main()
{
    Resolver r;
    printf("%d %d %d %d\n", r.post(1), r.post('a'), r.post(1l),
           r.post(short{1}));
    return 0;
}
