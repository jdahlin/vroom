/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2 T7: abstract declarators refused until a later step */
void d(int * [[gnu::aligned(8)]]);   /* an attribute with an effect */
