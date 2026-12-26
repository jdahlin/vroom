/* [temp.explicit]/1: an explicit instantiation whose template argument is a
   pointer to a member of an earlier type parameter */
//% flags -std=c++20
struct A {
  int d = 1;
};
template <int A::*> struct D {};
int t1(D<&A::d>) { return 1; }
template <class T, int T::*P> int t18(D<P>) { return 18; }
template int t18<A, &A::d>(D<&A::d>);
int t2(A a) { return a.d; }
int main() { return t1({}) + t18<A, &A::d>({}) + t2({}) - 20; }
