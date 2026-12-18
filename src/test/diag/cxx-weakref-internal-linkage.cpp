/* diag-flags: -std=c++11 */
/* [ext:gnu_attributes] weakref: internal linkage, at namespace scope, with
   an alias target */
static int target_given __attribute__((weakref("foo")));
static int no_target __attribute__((weakref));
int external __attribute__((weakref("foo")));
