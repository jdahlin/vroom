/* diag-vxx-flags: -std=c++20 -fsema2 --target=x86_64-linux-gnu */
/* [ext:clang_float16]: no parameter and no function's value is an __fp16 on
   x86-64 */
__fp16 value();
auto trailing() -> __fp16;
void parameter(__fp16 x);
void pointer(__fp16 *x);
__fp16 *result();
struct S {
    __fp16 operator()();
    void member(int, __fp16);
};
__fp16 narrowed = {1};
__fp16 list = {narrowed + 1};
template <class T> struct Is;
Is<decltype(narrowed)> is_half;
Is<decltype(narrowed + narrowed)> is_float;
