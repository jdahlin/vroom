/* [temp.explicit]/5: the partial specialization an explicit
   instantiation selects shall be defined, whatever the primary is */
/* diag-differs: clang names the specialization */
struct S {
  template<class T> static int v;
  template<class T> static int v<T*>;
};
template<class T> int S::v = 1;
template int S::v<int*>;
