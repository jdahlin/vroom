// Class templates as parameters.
template <class T> struct Box;
void box(Box<int>);
void boxes(Box<int> *, Box<long> *);
void vec(Box<Box<int>>);
template <class T> struct Box {}; template <class A, class... B> struct Many {}; void many(Many<int, Box<int>, Box<int> *, Many<char>>) {} void use(Box<int> a, Box<Box<int>> b) { box(a); boxes(0, 0); vec(b); }

// MANGLE: ?box@@YAXU?$Box@H@@@Z
// MANGLE: ?boxes@@YAXPEAU?$Box@H@@PEAU?$Box@J@@@Z
// MANGLE: ?many@@YAXU?$Many@HU?$Box@H@@PEAU1@U?$Many@D$$V@@@@@Z
// MANGLE: ?use@@YAXU?$Box@H@@U?$Box@U?$Box@H@@@@@Z
// MANGLE: ?vec@@YAXU?$Box@U?$Box@H@@@@@Z
