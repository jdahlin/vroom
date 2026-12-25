/* [temp.explicit]/10: a refused member body is an error, not dropped */
/* cxx-unsupported: lowering */
template<class T> struct X {
  int ok() { return 1; }
  int bad(T t) { return sizeof((_Complex double){}); }
};
template class X<int>;
