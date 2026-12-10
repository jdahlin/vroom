/* diag-flags: -x c++ -std=c++14 */
/* diag-differs: vcc's wording and [temp.expl.spec] */
namespace n1 { template<typename T> T pi1b = T(3); }
namespace other {
template<> double n1::pi1b<double> = 5.2;
}
