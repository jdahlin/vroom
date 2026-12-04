/* [expr.prim.lambda.closure]/8: a generic lambda without a lambda-capture
   converts to a pointer to function, by its conversion function template. */
int main()
{
    auto g = [](auto x) { return x + 1; };
    int (*gp)(int) = g;
    long (*lp)(long) = g;
    if (gp(1) != 2)
        return 1;
    if (lp(40) != 41)
        return 2;
    return 0;
}
