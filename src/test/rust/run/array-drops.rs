/* rust-run-needs: std */
/* rust-run-edition: 2021 */
/* what drops an array that only its table or its box knows */
struct D(u8);
impl Drop for D { fn drop(&mut self) { println!("drop {}", self.0); } }
trait T {}
impl T for [D; 2] {}
impl<X> T for (X,) {}
fn main() {
    { let _x: Box<dyn T> = Box::new([D(1), D(2)]); }
    { let _x: Box<dyn T> = Box::new(([D(3), D(4)],)); }
    let v = vec![[D(5), D(6)]];
    drop(v);
    let _e: Vec<[D; 0]> = vec![[]];
    let _b: Box<dyn std::any::Any> = Box::new([D(7), D(8), D(9)]);
}
