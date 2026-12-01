namespace n { void f(); }
using n::f [[clang::annotate("inline-me")]];
