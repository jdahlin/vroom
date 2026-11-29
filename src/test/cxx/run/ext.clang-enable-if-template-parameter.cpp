/* [ext:gnu_attributes] clang's enable_if on a namespace-scope function
   template whose condition names a parameter (partition_alloc's
   span_from_cstring): the template is declared, and the rest of the unit
   compiles.  The condition is not evaluated, so a call that would choose
   the template is refused: none is made here. */
template <typename C, unsigned long E>
constexpr unsigned long literal_length(const C (&str)[E])
    __attribute__((enable_if(str[E - 1u] == C{0}, "a string literal")))
{
    return E - 1;
}
template <class T> int twice(T x) { return 2 * x; }
int main() { return twice(21) - 42; }
