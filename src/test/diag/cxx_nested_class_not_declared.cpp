/* [class.nest]/3: a nested class defined outside its class is declared in
   that class first; a base's member does not count */
/* diag-differs: clang words it "no struct named 'X' in 'C'" */
struct B { struct X; };
struct C : B {};
struct C::X {};
struct C::V {};
