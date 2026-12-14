/* [class.copy.assign]/2: a declared move assignment operator deletes the
   implicit copy assignment, which an operator= template does not replace
   for a right operand of the class's own type */
struct P {
    int v = 0;
    P() = default;
    template <class T> P &operator=(const T &)
    {
        return *this;
    }
    P &operator=(P &&) = default;
};
static_assert(!__is_assignable(P &, P &), "");
static_assert(!__is_assignable(P &, const P &), "");
static_assert(__is_assignable(P &, P), "");
static_assert(__is_assignable(P &, int), "");

int main()
{
    P a;
    a = P();
    a = 3;
    return a.v;
}
