/* diag-vxx-flags: -std=c++20 -fsyntax-only */
/* CWG7, [class.dtor]/14: a class destroys its virtual bases itself, so an inherited virtual base's
   destructor is accessible in the class or its implicit destructor cannot be used. */
class A {
public:
    ~A();
};
class B : virtual private A {};
class C : public B {} c;

class Friend;
class Private {
    friend class Middle;
    friend class Friend;
    ~Private();
};
class Middle : virtual public Private {};
class Friend : public Middle {} accessible;
class Stranger : public Middle {} inaccessible;
