/* cxx-unsupported: dump */
template <bool B> int f(void (*)() noexcept(B), void (*)() noexcept(B));
void throwing();
void nonthrowing() noexcept;
int result = f(throwing, nonthrowing);
