/* reference.items.extern.unsafe-required: from edition 2024 on */
extern "C" {
    fn a();
}

mod inner {
    extern {}
    unsafe extern "C" {
        pub safe fn b();
    }
}

fn main() {}
