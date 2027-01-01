// RUN: not %clang_cc1 -fsyntax-only -verify -std=gnu++20 -ferror-limit 19 %s
// Creduced test case for the crash in RemoveNestedImmediateInvocation after compliation errros.

a, class b {                               template < typename c>                 consteval b(c /*% error */
} template <typename...> using d = b; /*% may error */
auto e(d<>) -> int:; /*% error */
} /*% may error */
f /*% error */
} /*% may error */
g() { /*% error */
                    auto h = "":(::i(e(h)) /*% error */
