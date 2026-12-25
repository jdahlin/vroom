/* diag-vxx-flags: -std=c++20  */
/* [dcl.init.aggr]/4.2, [over.match.list]/1: = { ... } does not take an explicit constructor, nor do the braces inside
   a designator's own */
struct handle { explicit handle(int); };
struct options { handle one; };
struct several { handle all[1]; };
options a{.one{1}};
options b{.one = {1}};
options c{.one = 1};
several d{.all{{1}}};
