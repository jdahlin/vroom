// A private module and an exported macro of one name, and a private module of
// the name of a function that is given out.
mod both {
    pub struct Both(pub u8);
}
mod made {
    pub struct Hidden;
    impl Hidden {
        pub const VALUE: i32 = 4;
    }
    pub fn made() -> i32 {
        2
    }
}
pub use both::Both;
pub use made::made;
#[macro_export]
macro_rules! both {
    () => {
        7
    };
}
pub fn unused() -> i32 {
    // (what no one uses is not made)
    made::Hidden::VALUE
}
