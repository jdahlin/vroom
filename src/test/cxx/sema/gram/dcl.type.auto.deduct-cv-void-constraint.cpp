// A type-constraint holds for the void cv auto deduces from no value.
template <class T>
concept Never = false;

const Never auto f() /*% error */
{
    return;
}
