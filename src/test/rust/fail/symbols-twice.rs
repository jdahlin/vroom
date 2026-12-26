/* rust-fail-flags: -c -o /dev/null */ /* Two items with a value may not ask for one symbol */
#[unsafe(no_mangle)]
pub extern "C" fn first() {}

mod inner {
    #[unsafe(export_name = "first")]
    pub static SECOND: u8 = 0;

    pub struct A;
    impl A {
        #[unsafe(no_mangle)]
        fn third() {}
    }
}

#[unsafe(export_name = "third")]
fn other() {}

/* (what is only declared may have been) */
unsafe extern "C" {
    #[link_name = "first"]
    fn again();
}

fn main() {
    unsafe { again() }
}
