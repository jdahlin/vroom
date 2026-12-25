/* #pragma redefine_extname: what it is not applied to, and what is ignored */
#pragma redefine_extname inner new_inner
static int inner(void) { return 1; }
#pragma redefine_extname only
#pragma redefine_extname
#pragma redefine_extname one two three
#pragma redefine_extname 3 three
int use(void) { return inner(); }
