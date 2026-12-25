/* [ext:gnu_static_float_init]: a const static data member of
   floating-point type initialized in its class, a GNU extension before
   C++11 */
//% flags -std=c++98
struct A { static const float x = 5.0f; };
