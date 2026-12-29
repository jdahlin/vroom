/* diag-vxx-flags: -std=c++20 */
/* [lex.phases]/2, [cpp.error]: the lines of the text are spliced */
#error one of: \
  FIRST, \
  SECOND
#warning a wor\
d
#error
int after;
