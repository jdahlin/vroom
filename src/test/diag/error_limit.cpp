/* -ferror-limit=N in C++: the error after the N-th is a fatal one, and it ends
   the compile in the middle of the analysis: each class below makes three more
   classes and then an error, 364 of them */
//% flags -ferror-limit=3
template <int Depth, int Branch>
struct Tree {
    Tree<Depth - 1, Branch * 3 + 1> first;
    Tree<Depth - 1, Branch * 3 + 2> second;
    Tree<Depth - 1, Branch * 3 + 3> third;
    static_assert(Branch < 0, "a branch");
};
template <int Branch>
struct Tree<0, Branch> {};

Tree<6, 0> tree;
