/* sema2: every __attribute__ after an array's declarator is the declared
 * variable's ([ext:gnu_attributes]), one or several.
 *
 * Why: two of them were a sequence, taken for the array type's, and a
 * visibility there was refused (compiler-rt's xray_init.cpp).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * FLAGS: -std=c++20 -fPIC
 * MATCH: of_two: two\(%rip\)
 * NO-MATCH: of_two: @GOTPCREL
 * NO-MATCH: of_one: @GOTPCREL
 */
struct Sled {
    int address;
};
extern "C" {
extern const Sled two[] __attribute__((visibility("hidden")))
__attribute__((aligned(8)));
extern const Sled one[] __attribute__((aligned(8), visibility("hidden")));
const Sled *of_two() { return two; }
const Sled *of_one() { return one; }
}
