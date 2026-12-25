/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: what an export-declaration may not export, and to which module a
   declaration is attached, on clang's lines */
module;
export int before;                    /* [module.interface]/1 */
int global;
extern "C" void c_function();
export module M;
int global;                           /* [basic.link]/10 */
namespace N {
export static int s;                  /* [module.interface]/3 */
export using ::global;
struct Kept;
export struct Kept;                   /* /6 */
export using N::Kept;                 /* /5 */
} // namespace N
export namespace {                    /* /3 */
int h;
}
namespace {
export int z;                         /* /1 */
}
enum E : int { e };
export enum E : int;                  /* /6 */
export extern "C++" void in_global();
export void in_global();              /* [basic.link]/10 */
export class K { static int m; void f(); };
export int K::m;                      /* /1: not at namespace scope */
export void K::f() {}                 /* /1 */
template <class T> void t(T);
export template <class T> void t(T);  /* /6 */
export static union { int u; };       /* /3 */
module :private;
export int priv;                      /* /1 */
