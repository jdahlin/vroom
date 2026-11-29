/* diag-mode: -c */
/* diag-flags: --target=x86_64-linux-gnu -std=c++20 */
/* [temp.expl.spec]: an explicit specialization declares no name its
   declaration only uses (u32): one the analysis refuses (_Complex in its
   body) leaves them known, so the error after it is the one reported. */
typedef unsigned u32;
template <class T> bool copy(T *) { return true; }
template <> bool copy<u32>(u32 *)
{
    _Complex double z = 0;
    return z == z;
}
void g(u32 n) { break; }
