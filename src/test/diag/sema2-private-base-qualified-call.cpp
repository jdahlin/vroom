struct A { static int f(int); int f(char *); int d; };
struct B : private A {};
struct P : B {
    int ok() { return ::A::f(1); }
    int non_static() { return ::A::f((char *)0); }
    int data() { return ::A::d; }
};
