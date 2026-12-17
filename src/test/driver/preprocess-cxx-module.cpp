// C++20 module and import directives under -E, as clang prints them
module;
export module foo.bar:part;
#define NAME baz
import NAME;
export import :other;
import <h.h>;
int module = 1, import = 2;
#define MOD module
MOD qq;
export
import x;
