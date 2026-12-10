/* [class.dtor]/12 (C++03 12.4/11): a virtual implicit destructor with no
   usual deallocation function, before C++11: the class stays usable */
/* diag-flags: -std=c++98 */
/* diag-differs: clang words it "no suitable member 'operator delete' in 'C'" */
struct CBase { virtual ~CBase(); };
struct C : CBase {
  static void operator delete(void *, const int &);
};
void test() { C c; }
int x = undeclared;
