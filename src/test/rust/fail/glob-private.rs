// `use m::*` takes only what may be named here

mod m {
    mod inner {
        pub fn f() {}
    }
    fn p() {}
    pub fn g() {
        p();
        inner::f();
    }
}
use m::*;
fn main() {
    g();
    p();
    inner::f();
}
