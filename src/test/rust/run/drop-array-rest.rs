/* What is left of an array that something may be moved out of: the last of the
   elements that are moved alone, and of the runs between them, goes first; a
   struct's fields go in their order. */
struct L(u32);
impl Drop for L { fn drop(&mut self) { print!("{} ", self.0); } }
struct S { a: L, b: L, c: L, d: L }
static mut YES: bool = true;
fn yes() -> bool { unsafe { YES } }
fn no() -> bool { !yes() }
fn all() -> [L; 5] { [L(0), L(1), L(2), L(3), L(4)] }
fn main() {
    { let x = [L(0), L(1), L(2), L(3)]; let [_, y, _, _] = x; print!("y "); drop(y); } println!();
    { let x = [[L(0), L(1)], [L(2), L(3)], [L(4), L(5)]]; let [[_, y], _, _] = x; print!("y "); drop(y); } println!();
    { let x = (L(0), L(1), L(2), L(3)); let (_, y, _, _) = x; print!("y "); drop(y); } println!();
    { let x = S{a:L(0), b:L(1), c:L(2), d:L(3)}; let S{b: y,..} = x; print!("y "); drop(y); } println!();
    { let x = [L(0), L(1), L(2), L(3)]; let [y @ .., _] = x; print!("y "); drop(y); } println!();
    { let x = [L(0), L(1), L(2), L(3)]; let [_, y@.., _] = x; print!("y "); drop(y); } println!();
    { let x = [L(0), L(1), L(2), L(3)]; if yes() { let [_, y, _, _] = x; print!("y "); drop(y); } } println!();
    { let x = [L(0), L(1), L(2), L(3)]; if no() { let [_, y, _, _] = x; print!("y "); drop(y); } } println!();
    { match [L(0), L(1), L(2), L(3)] { [_, y, _, _] => { print!("y "); drop(y); } } } println!();
    { let x = [(L(0), L(1)), (L(2), L(3))]; let [(_, y), _] = x; print!("y "); drop(y); } println!();
    { let x = all(); if no() { let [y @ .., _] = x; drop(y); } } println!();
    { let x = all(); if no() { let [_, y @ .., _] = x; drop(y); } } println!();
    { let x = all(); if no() { let [_, _, y, _, _] = x; drop(y); } } println!();
    { let x = all(); if no() { let [_, y, _, z, _] = x; drop(y); drop(z); } } println!();
    { let x = all(); if no() { let [.., y, _] = x; drop(y); } } println!();
    { let x = all(); let [_, y, _, z, _] = x; print!("a "); drop(z); drop(y); } println!();
    { let x = all(); let [_, ref y, _, z, _] = x; print!("a{} ", y.0); drop(z); } println!();
    { let x = all(); if no() { let [ref y @ .., z, _] = x; drop(z); let _ = y; } } println!();
    { let x = [all(), all()]; if no() { let [_, [_, y, ..]] = x; drop(y); } } println!();
    { let x = [(L(0), L(1)), (L(2), L(3)), (L(4), L(5))]; if no() { let [_, (_, y), _] = x; drop(y); } } println!();
}
