// what a trait says of the `impl A` that its function returns
trait S {
    fn items(&self) -> impl Iterator<Item = u32>;
    fn small(&self) -> impl Copy;
}
struct Wrong;
impl S for Wrong {
    fn items(&self) -> impl Iterator<Item = u8> {
        0..3u8
    }
    fn small(&self) -> &mut u8 {
        loop {}
    }
}
fn main() {}
