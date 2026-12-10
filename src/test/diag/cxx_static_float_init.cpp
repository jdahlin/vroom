/* [ext:gnu_static_float_init]: a const static data member of
   floating-point type initialized in its class, a GNU extension before
   C++11 */
/* diag-flags: -std=c++98 */
/* diag-differs: clang words it "in-class initializer for static data member of type 'const float' is a GNU extension" */
struct A { static const float x = 5.0f; };
