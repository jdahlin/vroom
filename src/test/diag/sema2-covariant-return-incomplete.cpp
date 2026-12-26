/* [class.virtual]/8: a covariant return type is complete, or the class being defined around the function: whose bases are
   judged */
struct Node {
    virtual ~Node();
};
struct Incomplete;
struct Iterator {
    virtual Node *get() const = 0;
};
struct A : Iterator {
    Incomplete *get() const override;
};
struct NotDerived {
    struct Inner : Iterator {
        NotDerived *get() const override;
    };
};
