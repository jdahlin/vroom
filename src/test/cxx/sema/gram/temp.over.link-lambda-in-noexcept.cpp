// A lambda in an exception specification makes no second template.
template <class T>
void f() noexcept(sizeof(T) && [] { return true; }())
{
}

template <class T>
void f() noexcept(sizeof(T) && [] { return true; }()) /*% error */
{
}
