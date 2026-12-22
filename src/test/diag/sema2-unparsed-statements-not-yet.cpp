/* diag-vxx-flags: -fsema2 -std=c++20 -fsyntax-only */
/* statements the parse did not finish are never taken for none */
template <typename T> void unfinished()
{
    enum S { value = T::error; };
}
