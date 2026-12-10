/* [temp.pre]/3: a variable template at class scope is a static data
   member template */
/* diag-flags: -std=c++98 -Wno-c++11-extensions -Wno-c++14-extensions */
/* diag-differs: clang words it "non-static data member 'wrong' cannot be declared as a template" */
class A {
  template<typename T> const T wrong;
  template<typename T> const T wrong_init = 5;
};
