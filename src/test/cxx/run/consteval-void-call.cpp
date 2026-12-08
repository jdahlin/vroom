/* cxx-run-vflags: -fvir-cxx=only */
// [expr.const]/13: an immediate invocation of a function returning void is a
// constant expression though it has no value.
consteval void no_return() {}
consteval void with_return() { return; }
consteval void with_return_void() { return void(); }

int calls;

void use()
{
    no_return();
    with_return();
    with_return_void();
    calls++;
}

int main()
{
    use();
    if (calls != 1)
        return 1;
    return 0;
}
