/* [temp.deduct.decl]/1, [temp.deduct]/5: an explicit instantiation whose
   template-id leaves a defaulted parameter out deduces it from the declared
   type (TValue = MO deduced as FC from the return type), the default used
   only where deduction leaves it; beside an overload of fewer parameters
   (V8's CodeStubAssembler::LoadArrayElement<ClosureFeedbackCellArray, ...>) */
template <class T> struct N { using ElementT = T; };
struct MO {}; struct FC {}; struct Arr { using ElementT = FC; };
template <class T> struct TN { int v = 0; };
struct A {
  template <class Array, class TIndex, class TValue = MO>
  TN<TValue> Load(TN<Array> a, int h, TN<TIndex> i, int o = 0) { TN<TValue> r; r.v = h + o + 1; return r; }
  template <class Array, class TIndex>
  TN<typename Array::ElementT> Load(TN<Array> a, TN<TIndex> i, int o = 0) { TN<typename Array::ElementT> r; r.v = o + 2; return r; }
};
template TN<FC> A::Load<Arr, int>(TN<Arr>, int, TN<int>, int);
template TN<MO> A::Load<Arr, long>(TN<Arr>, int, TN<long>, int);
template TN<FC> A::Load<Arr, int>(TN<Arr>, TN<int>, int);
int main() {
  A a;
  if (a.Load<Arr, int, FC>(TN<Arr>(), 3, TN<int>()).v != 4) return 1;
  if (a.Load<Arr, int>(TN<Arr>(), TN<int>(), 5).v != 7) return 2;
  return 0;
}
