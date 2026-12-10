/* diag-flags: -x c++ -std=c++11 */
/* diag-differs: vcc's wording and [basic.lookup.qual] */
namespace ns { enum E { EN }; }
int x1 = ns::E::EN;
int x2 = ns::E::EN::vvv;
