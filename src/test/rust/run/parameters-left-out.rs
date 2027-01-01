/* A parameter that #[cfg] leaves out takes the type parameter of its `impl A`
   with it. */
/* rust-run-needs: newer std */
fn add(a: u32, #[cfg(any())] b: impl IntoIterator<Item = u8>, c: impl Into<u64>) -> u64 {
    a as u64 + c.into()
}
fn main() {
    println!("{}", add(1, 2u32));
}
