// Two `*` with different ones: an error, or a lint where it was not always seen.
mod a {
    pub fn f() {}
    pub mod g {}
}
mod b {
    pub fn f() {}
}
mod both {
    pub use crate::a::*;
    pub use crate::b::*;
}
mod through {
    pub use crate::both::*;
}
mod before {
    pub use crate::later::*;
}
mod later {
    pub use crate::a::*;
    pub use crate::b::*;
}
mod late {
    use crate::first::*;
    #[derive(Clone)]
    pub struct S;
}
mod first {
    pub struct S;
}
mod user {
    use crate::first::*;
    use crate::late::*;
    fn f(_: S) {}
}
fn main() {
    both::f();
    through::f();
    before::f();
}
