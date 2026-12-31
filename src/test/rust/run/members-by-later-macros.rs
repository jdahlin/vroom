/* A macro that is there, among an impl's members, calls one that the file has
   only later. */
/* rust-run-edition: 2021 */
mod early {
    use crate::late::made;
    pub struct S;
    macro_rules! outer {
        () => {
            made!(five, 5);
        };
    }
    impl S {
        outer!();
    }
}
mod late {
    macro_rules! made {
        ($n:ident, $v:expr) => {
            pub fn $n() -> u32 {
                $v
            }
        };
    }
    pub(crate) use made;
}
fn main() {
    assert!(early::S::five() == 5);
}
