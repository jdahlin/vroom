/* cxx-unsupported: dump */
/* A function whose body could not be analysed, called in a constant
   expression: the call's refusal names the body's, not only that the
   evaluator stopped (V8's is_subtype_helper). */
struct S {
    template <class T> int t(T);
};
void o(int);
void o(char);
template <class T> consteval bool h()
{
    S s;
    s.t(&o);
    return true;
}
static_assert(h<int>());
