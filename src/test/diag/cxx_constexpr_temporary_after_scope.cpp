// [class.temporary]/6: a temporary bound to a reference declared in a block
// ends with the block; reading it later is not a constant expression.
/* diag-differs: clang adds notes for the read, the call and the temporary;
   vcc names the reason in the error */
constexpr int g()
{
    int *p = nullptr;
    {
        int &&c = 4;
        p = &c;
    }
    return *p;
}
constexpr int v = g();

constexpr int ok()
{
    int &&c = 4;
    int *p = &c;
    return *p;
}
static_assert(ok() == 4, "");
