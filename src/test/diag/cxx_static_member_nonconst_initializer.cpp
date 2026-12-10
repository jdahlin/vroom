/* [class.static.data]/4: a non-const static data member initialized in
   the class (CWG 75) */
/* diag-differs: clang words it "non-const static data member must be initialized out of line" */
/* diag-flags: -std=c++98 */
struct S {
    static int n = 0;
    static const int k = 1;
};
