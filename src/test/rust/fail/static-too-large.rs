// an address 2^28 bytes or more into a static is not evaluated: it is refused,
// not made one in another object
unsafe impl Sync for P {}
static mut A: [u8; 270000000] = [0; 270000000];
struct P(*const u8);
static Q: P = P(unsafe { (&A as *const [u8; 270000000] as *const u8).add(268435460) });
fn main() {
    println!("{}", Q.0 as usize);
}
