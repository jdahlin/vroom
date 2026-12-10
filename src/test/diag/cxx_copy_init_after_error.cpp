/* [dcl.init]/17.6.3: copy-initialization of a class from a scalar with no
   conversion is ill-formed, also after an unrelated earlier error */
/* diag-flags: -std=c++98 */
/* diag-differs: clang words it "no viable conversion from 'int' to 'u'" */
int x = undeclared;
union u { int a; char *b; };
u u3 = 1;
