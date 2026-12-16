/* -E wins over -c and -S, as clang: the text is written, nothing is compiled
   (meson preprocesses with -E -P -c) */
#define VALUE 7
not c VALUE
