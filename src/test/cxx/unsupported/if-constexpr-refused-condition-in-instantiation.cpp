/* [stmt.if]/2: in an instantiation, the discarded substatement of an
   if constexpr is not instantiated.  When the analysis refuses the
   condition, which substatement is discarded is unknown: the refusal is
   reported, and neither substatement is analysed (here the first, whose
   n->missing on an int * is an error only if it is instantiated; clang
   discards it).  LLVM's MDNode::dispatchRecalculateHash. */
template <class N> int read(N *n)
{
    if constexpr (sizeof((_Complex double){}) == 1)
        return n->missing;
    return 0;
}
int x = 0;
int r = read(&x);
