/* diag-vxx-flags: -std=c++20  */
/* [temp.deduct.type]/2: noexcept(B) deduced differently from two arguments;
   a noexcept one converts to a B specified false ([temp.deduct.call]/4.2) */
template <bool B> int f(void (*)() noexcept(B), void (*)() noexcept(B));
void throwing();
void nonthrowing() noexcept;
int specified = f<false>(throwing, nonthrowing);
int first = f(throwing, nonthrowing);
int second = f(nonthrowing, throwing);
