mod inner {
    #[macro_export]
    macro_rules! given {
        ($n:ident) => {
            fn $n() -> u32 {
                1
            }
        };
    }
    pub use given as one;
}
pub use inner::*;
