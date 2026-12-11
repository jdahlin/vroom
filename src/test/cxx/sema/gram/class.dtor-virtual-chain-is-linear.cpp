// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// expected-no-diagnostics
// a long chain of private virtual bases: each class's destructor check
// walks every virtual base once (the analysis was exponential).
class t0 { virtual void f(); };
class t1 : virtual t0 { virtual void f(); };
class t2 : virtual t1 { virtual void f(); };
class t3 : virtual t2 { virtual void f(); };
class t4 : virtual t3 { virtual void f(); };
class t5 : virtual t4 { virtual void f(); };
class t6 : virtual t5 { virtual void f(); };
class t7 : virtual t6 { virtual void f(); };
class t8 : virtual t7 { virtual void f(); };
class t9 : virtual t8 { virtual void f(); };
class t10 : virtual t9 { virtual void f(); };
class t11 : virtual t10 { virtual void f(); };
class t12 : virtual t11 { virtual void f(); };
class t13 : virtual t12 { virtual void f(); };
class t14 : virtual t13 { virtual void f(); };
class t15 : virtual t14 { virtual void f(); };
class t16 : virtual t15 { virtual void f(); };
class t17 : virtual t16 { virtual void f(); };
class t18 : virtual t17 { virtual void f(); };
class t19 : virtual t18 { virtual void f(); };
class t20 : virtual t19 { virtual void f(); };
class t21 : virtual t20 { virtual void f(); };
class t22 : virtual t21 { virtual void f(); };
class t23 : virtual t22 { virtual void f(); };
class t24 : virtual t23 { virtual void f(); };
class t25 : virtual t24 { virtual void f(); };
class t26 : virtual t25 { virtual void f(); };
class t27 : virtual t26 { virtual void f(); };
class t28 : virtual t27 { virtual void f(); };
class t29 : virtual t28 { virtual void f(); };
class t30 : virtual t29 { virtual void f(); };
class t31 : virtual t30 { virtual void f(); };
class t32 : virtual t31 { virtual void f(); };
class t33 : virtual t32 { virtual void f(); };
class t34 : virtual t33 { virtual void f(); };
class t35 : virtual t34 { virtual void f(); };
class t36 : virtual t35 { virtual void f(); };
class t37 : virtual t36 { virtual void f(); };
class t38 : virtual t37 { virtual void f(); };
class t39 : virtual t38 { virtual void f(); };
class t40 : virtual t39 { virtual void f(); };
t40 *p;
