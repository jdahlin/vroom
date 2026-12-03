/* [over.load], [dcl.spec.auto]/13: a function with another parameter-type-
   list beside one with a deduced return type is an overload, not a
   redeclaration (LLVM's PatternMatch: m_Value(Value *&) beside auto
   m_Value()) */
struct V { int n; };
struct any_ty { int k = 1; };
template <class T> struct bind_ty { T *&p; };
inline auto m_Value() { return any_ty(); }
inline bind_ty<V> m_Value(V *&v) { return {v}; }
inline bind_ty<const V> m_Value(const V *&v) { return {v}; }
int main()
{
    V x{7};
    V *p = &x;
    const V *q = &x;
    return m_Value().k + m_Value(p).p->n + m_Value(q).p->n == 15 ? 0 : 1;
}
