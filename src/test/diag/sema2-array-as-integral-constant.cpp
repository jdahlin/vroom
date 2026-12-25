/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [expr.const]/5, /10: an array, a pointer or nullptr where an integer constant is needed (the array was an internal error) */
int numbers[2];
int *pointer;
template <int t> struct Sized {
};
Sized<numbers> sized;
enum Unfixed { first = numbers, second = pointer, third = nullptr };
enum Fixed : int { fourth = numbers, fifth = nullptr };
