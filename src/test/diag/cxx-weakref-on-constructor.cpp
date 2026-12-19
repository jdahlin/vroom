/* [ext:gnu_attributes] weakref has no effect on a constructor: refused, not
   dropped */
struct A {
    __attribute__((weakref("target"))) A();
};
