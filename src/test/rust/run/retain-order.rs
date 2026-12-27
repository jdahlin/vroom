/* rust-run-needs: std */
// Each element that goes is dropped before the next is asked for.
struct D(u32);
impl Drop for D {
    fn drop(&mut self) { println!("drop {}", self.0); }
}
fn main() {
    let mut v: Vec<D> = (0..5).map(D).collect();
    v.retain(|d| {
        println!("ask {}", d.0);
        d.0 % 2 == 0
    });
    println!("{} left", v.len());
    v.retain_mut(|d| {
        println!("ask {}", d.0);
        d.0 += 1;
        d.0 == 3
    });
    println!("{} left: {}", v.len(), v[0].0);
}
