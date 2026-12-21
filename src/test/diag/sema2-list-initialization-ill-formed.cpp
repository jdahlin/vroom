/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [dcl.init.list], [dcl.init.aggr]: lists of classes ill-formed */

struct Point {
    int x;
    int y;
};

struct Sum {
    Sum(int a, int b);
};

Point excess{1, 2, 3};
Point narrowed{1.5, 2};
Sum argument_narrowed{1, 2.5};
Sum none{1};
