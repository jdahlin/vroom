/* [dcl.meaning]: a typedef declarator cannot be qualified (clang's rule);
   [class.union.anon]/3: an anonymous union in a namespace is static */
/* diag-flags: -std=c++98 */
/* diag-differs: clang adds an extra-qualification warning and words them its own way */
namespace N { typedef int type; }
typedef int N::type;
union { int a; };
