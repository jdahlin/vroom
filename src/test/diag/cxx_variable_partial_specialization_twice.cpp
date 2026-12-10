/* [basic.def.odr]/1: a variable partial specialization declared at
   namespace scope without an initializer is defined there */
/* diag-differs: clang adds a note at the first definition */
template<class T> int v = 1;
template<class T> int v<T*>;
template<class T> int v<T*> = 2;
