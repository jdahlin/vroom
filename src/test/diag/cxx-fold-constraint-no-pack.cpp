/* diag-flags: -x c++ -std=c++2c */
/* [temp.variadic]: a fold whose pattern has no pack is ill-formed */
template<class T> concept C = (true || ...);
static_assert(C<int>);
