/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [dcl.type.auto.deduct]/2.2: a direct-initialization deduces auto from no braced-init-list */
auto *a = new auto({1});
auto *b = new auto{{1}};
auto *c = new decltype(auto)({1});
auto d({1});
auto e{{1}};
auto f{1};
