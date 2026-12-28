// missed: the lookup finds the friend of a class defined later
struct Friendly {
    friend int near(Friendly *);
};
int own(Friendly *p) { return asks_friend(p); }
