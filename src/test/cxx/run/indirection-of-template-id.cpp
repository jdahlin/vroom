// [expr.unary.op]/1, [over.over]/5: * of &f<T>, resolved once T is known, is
// the function, an lvalue; the call names its specialization.
template<class A,class B>constexpr bool same=false; template<class A>constexpr bool same<A,A> =true;
template<class T>int s(T){return 1;} struct Q{template<class T>static int m(T){return 2;}};
static_assert(same<decltype(*&s<int>),int(&)(int)>); static_assert(same<decltype(&s<int>),int(*)(int)>);
static_assert(same<decltype(**&Q::m<int>),int(&)(int)>);
template<class T>int h(T t){static_assert(same<decltype(*&s<T>),int(&)(T)>);
 int(&r)(T)=*&Q::m<T>; return r(t)+(*&s<T>)(t)+(**s<T>)(t);}
int(&w)(int)=*&s<int>;
int main(){return h(1L)+w(1)-5;}
