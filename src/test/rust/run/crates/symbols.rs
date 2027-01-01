/* Functions of impls that have a name for all (crate-symbols.rs) */
struct Own;

impl Own {
    #[no_mangle]
    fn own_two() -> u8 {
        2
    }
}

trait Three {
    fn own_three() -> u8;
}

impl Three for Own {
    #[no_mangle]
    fn own_three() -> u8 {
        3
    }
}
