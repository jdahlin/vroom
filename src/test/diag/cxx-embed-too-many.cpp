/* diag-vxx-flags: -std=c++26 */
/* a template's array with fewer elements than #embed has bytes */
template <int N> int sized()
{
    unsigned char a[N] = {
#embed "cxx-embed-too-many.cpp" limit(5)
    };
    return a[0];
}
int enough = sized<5>();
int few = sized<3>();
