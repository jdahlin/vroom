/* A result that is a vector of bool on arm64 has one class for each register it is in.
 *
 * Why: the description said one or three registers and had the classes of four, which the verifier
 * of VIR refuses.  Small ones are returned as LLVM widens their lanes: eight in d0.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -fvir-verify
 * TEXT: three: bl\s+get_three
 * TEXT: eight: bl\s+get_eight
 * TEXT: eight: \bd0\b
 * TEXT: sixteen: bl\s+get_sixteen
 */
typedef _Bool B3 __attribute__((ext_vector_type(3)));
typedef _Bool B8 __attribute__((ext_vector_type(8)));
typedef _Bool B16 __attribute__((ext_vector_type(16)));
B3 get_three(void);
B8 get_eight(void);
B16 get_sixteen(void);
void three(B3 *to) { *to = get_three(); }
void eight(B8 *to) { *to = get_eight(); }
void sixteen(B16 *to) { *to = get_sixteen(); }
