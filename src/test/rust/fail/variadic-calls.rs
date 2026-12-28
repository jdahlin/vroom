/* What a function with C's `...` may be given. */
unsafe extern "C" {
    fn takes(a: u32, ...);
}

extern "C" fn callback() {}

fn main() {
    unsafe {
        takes(1);
        takes(1, 2, 3u64, 4.0f64);
        takes(1, 2u8);
        takes(1, 2, 3i16);
        takes(1, 3.0f32);
        takes(1, true);
        takes(1, callback);
    }
}
