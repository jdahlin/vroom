/* [temp.explicit]/10: a refused member body is an error, not dropped */
/* cxx-unsupported: lowering */
template<class T> struct X {
  int ok() { return 1; }
  int bad(T t) { return __builtin_va_arg_pack(); }
};
template class X<int>;
