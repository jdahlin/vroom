/* a call deduced as one before finds its specialization again
   (Context::deduced_calls), but where that depends on more than what was
   deduced */
extern "C" int printf(const char *, ...);

/* [expr.prim.lambda.closure]/1: the default argument's lambda-expression is of
   a unique type for each call */
template <class T, class Tag = decltype([] {})> int calls(T)
{
    static int count;
    return ++count;
}

/* [temp.deduct]/8: refused while Late is incomplete, then a candidate */
struct Late;
template <class T, int = sizeof(T)> constexpr int complete(T *)
{
    return 1;
}
constexpr int complete(...)
{
    return 0;
}
constexpr int before = complete(static_cast<Late *>(nullptr));
struct Late {
    int member;
};
constexpr int after = complete(static_cast<Late *>(nullptr));

/* the conversion of an argument whose parameter is not dependent is asked for
   each call */
struct Number {
    operator int() const
    {
        return 7;
    }
};
struct Other {
};
template <class T> int converted(T, int n)
{
    return n;
}
template <class T> int converted(T, Other)
{
    return -1;
}

template <class T, class U = T> int size_of(T)
{
    return sizeof(U);
}

int main()
{
    int same = calls(1);
    same += calls(1);
    printf("%d %d %d\n", same, before, after);
    printf("%d %d %d\n", converted(1, Number()), converted(1, Other()),
           converted(1, 3));
    printf("%d %d %d\n", size_of('a'), size_of<long>('a'), size_of('b'));
}
