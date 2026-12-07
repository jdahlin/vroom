// [conv.qual]: a qualification conversion below the first pointer level
// keeps the address in a constant expression.
int *pointer = 0;
const int *const &reference_to = pointer;
static_assert(&reference_to == &pointer, "");

int main()
{
    int value = 5;
    pointer = &value;
    if (*reference_to != 5)
        return 1;
    return 0;
}
