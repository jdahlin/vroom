/* rust-run-needs: core */
/* rust-run-edition: 2021 */
/* a `&mut` that a method takes as its `self` is lent to it, not moved */
struct Count(u8);
trait Step: Sized { fn step(self) -> u8; fn twice(self) -> u8; }
impl<'a> Step for &'a mut Count {
    fn step(self) -> u8 { self.0 += 1; self.0 }
    fn twice(self) -> u8 { self.step(); self.step(); self.0 }
}
trait Write: Sized { fn put(self, x: u8) -> Result<(), u8>; fn all(self, x: u8) -> Result<(), u8>; }
impl Write for &mut Count {
    fn put(self, x: u8) -> Result<(), u8> { if x > 9 { return Err(x); } self.0 += x; Ok(()) }
    fn all(self, x: u8) -> Result<(), u8> {
        match self.put(x) { Ok(v) => v, Err(e) => return Err(e) }
        self.put(1)?;
        self.put(x + 1)
    }
}
trait Total: Sized { fn total(self) -> u32; }
impl<I: Iterator<Item = u8>> Total for I {
    fn total(mut self) -> u32 { let mut n = 0; while let Some(x) = self.next() { n = n * 10 + x as u32 + 1; } n }
}
enum List { Open { left: u8 }, Closed(u32) }
impl Iterator for List {
    type Item = u8;
    fn next(&mut self) -> Option<u8> {
        match self {
            List::Open { left: 0 } => None,
            List::Open { left } => { *left -= 1; Some(*left) }
            List::Closed(_) => None,
        }
    }
}
impl List {
    fn close(&mut self) {
        if let List::Open { .. } = *self {
            *self = List::Closed(self.total());
        }
    }
}
fn both(c: &mut Count) -> u8 { c.step() + c.step() }
fn main() {
    let mut c = Count(1);
    println!("{} {}", both(&mut c), (&mut c).twice());
    println!("{:?} {:?} {}", (&mut c).all(3), (&mut c).all(9), c.0);
    let mut l = List::Open { left: 3 };
    l.close();
    if let List::Closed(n) = l { println!("{}", n); }
    let mut step = || { let r = &mut c; r.step(); r.step() };
    println!("{} {}", step(), step());
}
