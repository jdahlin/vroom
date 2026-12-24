/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [module.unit]/8: an implementation unit imports its interface, of which
   there is no compiled form: one error, no other after it */
module M.x;
int a = unknown;
