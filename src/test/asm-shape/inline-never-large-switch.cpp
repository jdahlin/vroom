/* A switch costs the inliner its table or its compares: a function that names a hundred things is called, and the
 * three-case one is copied.
 *
 * Why: a switch counted as one instruction, and V8's WasmOpcodes::OpcodeName, 700 cases, was copied into each caller, 27 KB
 * at a time.
 *
 * TARGET: x86_64-linux-gnu
 * FLAGS: -std=c++20
 * COUNT: _Z3usei: call: 1
 */
#define TEN(m, n) m(n##0) m(n##1) m(n##2) m(n##3) m(n##4) m(n##5) m(n##6) m(n##7) m(n##8) m(n##9)
#define CASE(n) case 1##n: return "case " #n;
inline const char *name(int code)
{
    switch (code) {
        TEN(CASE, 1) TEN(CASE, 2) TEN(CASE, 3) TEN(CASE, 4) TEN(CASE, 5) TEN(CASE, 6)
        TEN(CASE, 10) TEN(CASE, 11) TEN(CASE, 12) TEN(CASE, 13) TEN(CASE, 14) TEN(CASE, 15)
    }
    return "none";
}
extern int bytes[];
inline int size(int code)
{
    switch (code) {
    case 1: return bytes[4];
    case 2: return bytes[9];
    case 3: return bytes[1];
    }
    return 0;
}
char use(int code) { return name(code)[size(code)]; }
char other(int code) { return name(code + 1)[1]; }
