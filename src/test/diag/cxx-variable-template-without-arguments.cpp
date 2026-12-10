/* diag-flags: -x c++ -std=c++14 */
/* diag-differs: vcc's wording and [temp.names] */
template<typename T> T pi = T(3.14);
int ok = pi<int>;
int bad = pi;
