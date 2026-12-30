// [temp.arg.template]: by the class-key its template is declared with, defined or not
template <class T> struct DeclaredStruct;
template <class T> class DeclaredClass;
template <class T> union DeclaredUnion;
template <class T> struct Defined {};
template <class T> using Alias = T;
template <template <class> class C> void f() {}
void g(DeclaredStruct<int> *) {}
void g(DeclaredClass<int> *) {}
void g(DeclaredUnion<int> *) {}
void use()
{
    f<DeclaredStruct>();
    f<DeclaredClass>();
    f<DeclaredUnion>();
    f<Defined>();
    f<Alias>();
}
// MANGLE: ??$f@$$YAlias@@@@YAXXZ
// MANGLE: ??$f@TDeclaredUnion@@@@YAXXZ
// MANGLE: ??$f@UDeclaredStruct@@@@YAXXZ
// MANGLE: ??$f@UDefined@@@@YAXXZ
// MANGLE: ??$f@VDeclaredClass@@@@YAXXZ
// MANGLE: ?g@@YAXPEAT?$DeclaredUnion@H@@@Z
// MANGLE: ?g@@YAXPEAU?$DeclaredStruct@H@@@Z
// MANGLE: ?g@@YAXPEAV?$DeclaredClass@H@@@Z
