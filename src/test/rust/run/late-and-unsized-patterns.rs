/* rust-run-needs: core */
/* what `let (u, b);` declares, given values later, is dropped once, and a pattern
   on a struct whose last field has no size finds that field.  Either crashed */
struct D(&'static str); impl Drop for D { fn drop(&mut self) { println!("drop {}", self.0); } }
fn late() { let (s, t) = (D("s"), D("t")); let (u, b); u = D("u"); b = [&t, &s]; println!("{} {}", u.0, b[0].0); let x; x = D("x"); }
trait Shape { fn area(&self) -> u32; }
struct Square(u32);
impl Shape for Square { fn area(&self) -> u32 { self.0 * self.0 } }
/* the last field is behind one of less alignment, and behind one that is dropped */
struct Tagged<T: ?Sized> { tag: u8, of: T }
struct Owner<T: ?Sized> { name: Box<str>, of: T }
fn main() {
    late();
    let nested: Box<Tagged<Tagged<dyn Shape>>> = Box::new(Tagged { tag: 1, of: Tagged { tag: 2, of: Square(5) } });
    let Tagged { tag, of: Tagged { tag: inner, of: shape } } = &*nested;
    println!("{} {} {}", tag, inner, shape.area());
    let owner: Box<Owner<Tagged<[u64]>>> = Box::new(Owner { name: "owner".into(), of: Tagged { tag: 3, of: [7, 8, 9] } });
    let &Owner { ref name, of: Tagged { of: ref numbers, .. } } = &*owner;
    println!("{} {:?}", name, numbers);
    if let Tagged { of: [first, .., last], .. } = &owner.of { println!("{} {}", first, last); }
}
