/* cxx-run-flags: -std=c++20 -fsema2 */
/* [expr.type.conv]/1: X::value_type(e), where X's class comes of an argument
   of a template template-parameter: the parser does not know the name for a
   type's, analysis finds that it is one (nlohmann/json's object_t). */
template<class V>struct map{typedef V value_type;enum e{z,o};struct c{int a;c(int x,int y):a(x+y){}};};
template<template<class V>class O>struct BJ{using object_t=O<int>;};
using B=BJ<map>;
template<class T>int t(T v){return typename T::x(1);}
template<class T>struct U{int f(){return B::object_t::value_type(T(3))+typename BJ<map>::object_t::c(1,sizeof(T)).a;}};
int main(){int r=B::object_t::value_type(5.5)+(int)B::object_t::e(1)+B::object_t::c(1,2).a+B::object_t::value_type();
return r + U<int>{}.f() - 17;}
