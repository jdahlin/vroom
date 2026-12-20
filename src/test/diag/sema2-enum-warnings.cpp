/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: clang's -Wenum-too-large and -Wredeclared-class-member on
   well-formed enumerations ([dcl.enum]/2, /7, [class.mem]/5) */
enum Wraps { w1 = 0xFFFFFFFFFFFFFFFEull, w2, w3 };
enum TooWide { tw1 = -__LONG_MAX__ - 1, tw2 = 2 * (unsigned long)__LONG_MAX__ };
struct S {
    enum F { w };
    enum F;
    enum class G : int;
    enum class G : int;
};
