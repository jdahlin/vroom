// RUN: %clang_cc1 -std=c++98 -Wno-c++14-extensions -fsyntax-only -verify %s
// expected-no-diagnostics
// [temp.explicit]/2 ([impl.clang]): before C++11 clang accepts an explicit
// instantiation of a variable template outside the namespaces enclosing it,
// named directly or through a using-directive.
namespace n1 { template<typename T> T pa = T(3.14); template<typename T> T pb = T(1); }
namespace u1 { using namespace n1; template float pa<float>; }
namespace u2 { template float n1::pb<float>; }
