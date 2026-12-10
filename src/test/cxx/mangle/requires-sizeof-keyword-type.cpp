// [abi:expressions]: sizeof of a built-in type in a requires-clause folds to
// its size (Lm <size> E), however many keywords write it (vcc's print.h).

template <typename T>
int a(T) requires(sizeof(T) <= sizeof(unsigned long long)) { return 1; }
template <typename T>
int b(T) requires(sizeof(T) <= sizeof(long int)) { return 1; }
template <typename T>
int c(T) requires(sizeof(T) >= sizeof(signed char)) { return 1; }
template <typename T>
int d(T) requires(sizeof(T) >= sizeof(unsigned short int)) { return 1; }
template <typename T>
int e(T) requires(sizeof(T) <= sizeof(unsigned)) { return 1; }
template <typename T>
int f(T) requires(sizeof(T) >= sizeof(bool)) { return 1; }

int caller() { return a(1) + b(1) + c(1) + d(1) + e(1) + f(1); }
// MANGLE: _Z1aIiEiT_QlestS0_Lm8E
// MANGLE: _Z1bIiEiT_QlestS0_Lm8E
// MANGLE: _Z1cIiEiT_QgestS0_Lm1E
// MANGLE: _Z1dIiEiT_QgestS0_Lm2E
// MANGLE: _Z1eIiEiT_QlestS0_Lm4E
// MANGLE: _Z1fIiEiT_QgestS0_Lm1E
