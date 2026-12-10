/* [ext:gnu_static_float_init] before C++11 a const static data member
   of floating-point type initialized in its class */
/* cxx-run-flags: -std=c++98 -Wno-gnu-static-float-init */
struct A {
    static const float x = 5.0f;
    static const double y = 0.25;
};

int main()
{
    if (A::x != 5.0f || A::y * 4 != 1.0)
        return 1;
    return 0;
}
