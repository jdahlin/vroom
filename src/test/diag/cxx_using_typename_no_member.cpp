/* [namespace.udecl]/1: using typename names a member of the namespace or
   class its nested-name-specifier nominates */
/* diag-differs: clang words it "no member named 'FFG' in namespace 'N'" */
namespace N { void FFF() {} }
using typename N::FFG;
class CCC { public: void AAA() { } };
class DDD : public CCC { public: using typename CCC::AAB; };
