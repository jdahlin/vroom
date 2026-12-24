/* diag-vxx-flags: -std=c++20 -fsema2 */
/* no module unit: nothing may be exported ([module.interface]/1) */
export int a;
export { int b; }
namespace N { export int c; }
int d = a + b + N::c;
