// Boost.System result<std::tuple<...>> from a tuple of references: the
// constructibility traits see libstdc++ tuple's converting constructors, whose
// default arguments name its private members (_ImplicitCtor): the access is
// checked in the template's context ([temp.deduct]/8).
// EXPECT: pass
#include <tuple>
using S3 = std::tuple<const int&, const int&, const int&>; using T3 = std::tuple<int, int, int>;
static_assert(__is_constructible(T3, S3), "builtin");
static_assert(__is_constructible(T3, const S3&), "builtin cref");
static_assert(__is_constructible(T3, const T3&), "copy");
static_assert(__is_constructible(T3, int, int, int), "elems");
static_assert(__is_constructible(std::tuple<int>, std::tuple<const int&>), "1");
static_assert(__is_constructible(std::tuple<int,int>, std::tuple<const int&,const int&>), "2");
static_assert(__is_constructible(std::tuple<int,int>, std::tuple<int,int>), "2c");
static_assert(__is_constructible(std::tuple<int,int,int>, std::tuple<int,int,int>&&), "3c");
static_assert(__is_constructible(std::tuple<int,int,int>, std::tuple<long,long,long>), "3 long");
static_assert(__is_constructible(std::tuple<int,int,int>, std::tuple<const int&, int, int>), "3 mixed");
