// an import that names nothing is one error: its uses are none, and all else is checked
use missing::Thing;
use inner::{gone, private, there};

mod inner {
    fn private() {}
    pub fn there() {}
}

mod other {
    pub fn f() {
        Thing::new();
    }
}

fn uses(thing: Thing) -> Thing {
    gone(1);
    Thing::new(thing)
}

fn main() {
    there();
    private();
    unknown();
    let wrong: u8 = "a";
    inner::absent();
    {
        use inner::nothing;
        nothing();
    }
    nothing();
}
