/* [conv.lval]/3.1: an lvalue of type std::nullptr_t converted to a prvalue is
   a null pointer constant without a read of the object; the expression that
   gives the lvalue is evaluated (Boost.JSON's try_as_null().value()) */
using null_type = decltype(nullptr);

int calls;
null_type object;

static null_type &reference()
{
    calls++;
    return object;
}
struct Holder {
    null_type held = nullptr;
    null_type value()
    {
        return reference();
    }
};
static Holder &holder()
{
    calls++;
    static Holder made;
    return made;
}
constexpr int *constant = object;
static_assert(constant == nullptr);

int main()
{
    null_type copy = reference();
    if (calls != 1 || copy != nullptr)
        return 1;
    int *pointer = reference();
    if (calls != 2 || pointer)
        return 2;
    if (!(reference() == nullptr) || calls != 3)
        return 3;
    const void *chosen = calls == 3 ? reference() : nullptr;
    if (calls != 4 || chosen)
        return 4;
    int Holder::*member = holder().held;
    if (calls != 5 || member)
        return 5;
    (void)Holder().value();
    bool truth(reference());
    return calls != 7 || truth;
}
