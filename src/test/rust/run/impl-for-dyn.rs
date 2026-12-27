/* rust-run-needs: std */
/* reference.items.impl.trait.orphan-rule: `dyn A` is as much the crate's own as A,
   and so is a Box or Pin of what is */
use std::fmt;
use std::pin::Pin;
trait Shape { fn area(&self) -> u32; }
struct Square(u32);
impl Shape for Square { fn area(&self) -> u32 { self.0 * self.0 } }
impl fmt::Display for dyn Shape { fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result { write!(f, "shape {}", self.area()) } }
impl From<Square> for Box<dyn Shape> { fn from(s: Square) -> Self { Box::new(s) } }
impl From<Box<Square>> for Option<u32> { fn from(s: Box<Square>) -> Self { Some(s.0) } }
impl Clone for Box<dyn Shape> { fn clone(&self) -> Self { Box::new(Square(self.area())) } }
impl PartialEq for Pin<Box<Square>> where { fn eq(&self, _: &Self) -> bool { true } }
fn main() {
    let b: Box<dyn Shape> = Square(3).into();
    println!("{} {}", b, b.clone().area());
    println!("{:?}", Option::<u32>::from(Box::new(Square(4))));
}
