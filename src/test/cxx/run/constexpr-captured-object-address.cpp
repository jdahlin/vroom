// [expr.prim.lambda.capture]/12: an object captured by reference is that
// object: its address compares unequal to null in a constant expression
int run(int i)
{
    int seen = 0;
    [&](auto) { static_assert(&i != nullptr, ""); seen += i; }(0);
    [&](int) { static_assert(&i != nullptr, ""); seen += i; }(0);
    return seen;
}

int main(int argc, char **) { return run(argc) == 2 * argc ? 0 : 1; }
