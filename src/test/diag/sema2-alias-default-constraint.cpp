/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [temp.alias]/2, [temp.deduct]/8: what an alias template written in a
   default template argument requires is asked where the default is used,
   of an alias, class or variable template; an explicit argument never
   asks it */
template <class T>
    requires(sizeof(T) == 1)
using Byte = T;

template <class T, class U = Byte<T>> using Alias = U;
template <class T, class U = Byte<T>> struct Class {};
template <class T, class U = Byte<T>> int variable = 0;

Alias<int, int> explicit_alias;
Alias<char> byte_alias;
Class<int, int> explicit_class;
Class<char> byte_class;
int explicit_variable = variable<int, int> + variable<char>;

Alias<int> rejected_alias;
Class<int> rejected_class;
int rejected_variable = variable<int>;
