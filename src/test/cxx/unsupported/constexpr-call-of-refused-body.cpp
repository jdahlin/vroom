/* cxx-unsupported: dump */
/* A function whose body could not be analysed, called in a constant
   expression: the call's refusal names the body's, not only that the
   evaluator stopped (V8's is_subtype_helper). */
template <class T> consteval bool h()
{
    T t = sizeof((_Complex double){});
    return t != 0;
}
static_assert(h<int>());
