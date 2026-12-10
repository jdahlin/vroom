/* [class.pre]/3: a qualified class definition names a class its namespace
   declared, in a namespace enclosing that declaration */
/* diag-flags: -std=c++98 */
/* diag-differs: clang words them "no struct named", "cannot define or redeclare 'G' here" and "conflicts with typedef" */
namespace cwg417 {
  struct G;
  namespace N { struct E; struct D; typedef D DT; }
  using namespace N;
  struct cwg417::E {};
  namespace M { struct cwg417::G {}; }
  struct N::DT {};
  struct N::Q {};
}
