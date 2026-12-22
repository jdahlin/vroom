/* cxx-run-flags: -std=c++20 -fsema2 */
/* [ext:clang_type_traits]: the construction, assignment and relationship
   traits, each answer clang's; dependent ones asked again at
   instantiation */
struct B {}; struct D : B {}; struct P : private B {};
struct X { X() = default; X(int); explicit X(char, char); X(const X&); };
struct T { int a; }; struct N { N() noexcept(false); }; struct E { explicit E(int); };
struct R { int &r; }; struct C { const int c; };
 struct Pv { private: Pv(); ~Pv(); };
union U { int i; float f; }; struct I;
static_assert(__is_constructible(int));
static_assert(__is_constructible(int,int));
static_assert(!__is_constructible(int&,int));
static_assert(!__is_constructible(int&&,int&));
static_assert(!__is_constructible(int*,void*));
static_assert(!__is_constructible(void));
static_assert(__is_constructible(int[2]));
static_assert(__is_constructible(X,double));
static_assert(__is_constructible(X,char,char));
static_assert(!__is_constructible(Pv));
static_assert(!__is_constructible(R));
static_assert(__is_constructible(B,D));
static_assert(__is_constructible(B&,D&));
static_assert(!__is_constructible(B&,P&));
static_assert(!__is_constructible(int()));
static_assert(__is_trivially_constructible(X));
static_assert(!__is_trivially_constructible(X,int));
static_assert(__is_trivially_constructible(T,const T&));
static_assert(__is_trivially_constructible(int,double));
static_assert(!__is_nothrow_constructible(N));
static_assert(!__is_nothrow_constructible(X,int));
static_assert(__is_nothrow_constructible(T));
static_assert(!__is_assignable(int,int));
static_assert(__is_assignable(int&,int));
static_assert(__is_assignable(int&,double));
static_assert(!__is_assignable(R&,R));
static_assert(!__is_assignable(C&,C));
static_assert(__is_assignable(B&,D));
static_assert(__is_assignable(int*&,int[3]));
static_assert(!__is_assignable(void,int));
static_assert(__is_trivially_assignable(T&,T));
static_assert(__is_trivially_assignable(int&,int));
static_assert(__is_nothrow_assignable(T&,const T&));
static_assert(__is_base_of(B,D));
static_assert(__is_base_of(B,P));
static_assert(__is_base_of(B,B));
static_assert(!__is_base_of(int,int));
static_assert(!__is_base_of(U,U));
static_assert(!__is_base_of(D,B));
static_assert(__is_base_of(const B, volatile D));
static_assert(__is_convertible(D*,B*));
static_assert(!__is_convertible(P*,B*));
static_assert(__is_convertible(void,void));
static_assert(!__is_convertible(int,void));
static_assert(__is_convertible(int[2],int*));
static_assert(__is_convertible(int(),int(*)()));
static_assert(!__is_convertible(int,int&));
static_assert(__is_nothrow_convertible(int,long));
static_assert(__is_layout_compatible(T,T));
static_assert(__is_layout_compatible(int,const int));
static_assert(!__is_layout_compatible(int,unsigned));
static_assert(__is_pointer_interconvertible_base_of(B,D));
static_assert(__is_pointer_interconvertible_base_of(T,T));
template <class T, class U> struct conv { static constexpr bool v = __is_convertible(T, U); };
static_assert(conv<D *, B *>::v);
static_assert(!conv<B *, D *>::v);
template <class T> constexpr bool c = __is_constructible(T, int);
static_assert(c<int>);
static_assert(!c<int *>);
template <class T> concept base = __is_base_of(B, T);
static_assert(base<D>);
/* (the destructor's access, triviality and exceptions; arrays) */
struct Gone { private: ~Gone(); };
struct Throwing { ~Throwing() noexcept(false); };
struct Own { ~Own(); };
struct M { Gone a; };
struct H { Throwing b; };
struct Guarded { protected: ~Guarded(); }; struct Q : Guarded {};
static_assert(!__is_constructible(Gone));
static_assert(!__is_nothrow_constructible(Gone));
static_assert(!__is_trivially_constructible(Gone));
static_assert(!__is_destructible(Gone));
static_assert(!__is_nothrow_destructible(Gone));
static_assert(__is_constructible(Throwing));
static_assert(!__is_nothrow_constructible(Throwing));
static_assert(!__is_trivially_constructible(Throwing));
static_assert(__is_destructible(Throwing));
static_assert(!__is_nothrow_destructible(Throwing));
static_assert(__is_constructible(Own));
static_assert(__is_nothrow_constructible(Own));
static_assert(!__is_trivially_constructible(Own));
static_assert(__is_destructible(Own));
static_assert(__is_nothrow_destructible(Own));
static_assert(!__is_constructible(M));
static_assert(!__is_nothrow_constructible(M));
static_assert(!__is_trivially_constructible(M));
static_assert(!__is_destructible(M));
static_assert(!__is_nothrow_destructible(M));
static_assert(__is_constructible(H));
static_assert(!__is_nothrow_constructible(H));
static_assert(!__is_trivially_constructible(H));
static_assert(__is_destructible(H));
static_assert(!__is_nothrow_destructible(H));
static_assert(!__is_constructible(Guarded));
static_assert(!__is_nothrow_constructible(Guarded));
static_assert(!__is_trivially_constructible(Guarded));
static_assert(!__is_destructible(Guarded));
static_assert(!__is_nothrow_destructible(Guarded));
static_assert(__is_constructible(Q));
static_assert(__is_nothrow_constructible(Q));
static_assert(!__is_trivially_constructible(Q));
static_assert(__is_destructible(Q));
static_assert(__is_nothrow_destructible(Q));
static_assert(__is_constructible(Gone&,Gone&));
static_assert(__is_nothrow_constructible(Throwing&,Throwing&));
static_assert(!__is_constructible(Gone[2]));
static_assert(!__is_destructible(Gone[2]));
static_assert(__is_destructible(Gone&));
static_assert(__is_convertible(Gone&,Gone&));
static_assert(__is_layout_compatible(const int[2],int[2]));
static_assert(!__is_layout_compatible(int[2],int[3]));
static_assert(!__is_layout_compatible(int*[2],const int*[2]));
static_assert(__is_layout_compatible(const int[2][3],volatile int[2][3]));
/* (more than four types, direct and dependent) */
struct Four {
    Four(int, int, int, int);
};
static_assert(__is_constructible(Four, int, int, int, int));
static_assert(!__is_constructible(Four, int, int, int, int *));
template <class T> constexpr bool four =
    __is_constructible(Four, T, T, T, T);
static_assert(four<int>);
static_assert(!four<int *>);
/* (a public defaulted destructor cannot undo implicit deletion) */
struct Hidden {
  private:
    ~Hidden() = default;
};
struct Holds {
    Hidden hidden;
    ~Holds() = default;
};
static_assert(!__is_destructible(Holds));
static_assert(!__is_destructible(Hidden));
static_assert(!__is_trivially_destructible(Hidden));
static_assert(__is_trivially_destructible(Hidden &));
template <class T, class U> int assignable()
{
    return __is_assignable(T, U);
}
int main()
{
    return assignable<int &, int>() + 2 * assignable<int, int>() - 1;
}
