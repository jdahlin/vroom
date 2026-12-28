/* Rhs = Self: the lifetimes too */
trait Join<Rhs = Self> {
    fn join(&mut self, other: Rhs);
}
struct Held<'a>(&'a u8);
impl<'a> Join for Held<'a> {
    fn join(&mut self, other: Held<'a>) {
        self.0 = other.0;
    }
}
fn main() {
    let zero = 0;
    let mut all = Held(&zero);
    {
        let short = 1;
        all.join(Held(&short));
    }
    all.join(Held(&zero));
}
