/* An alias uses each type that it is given; lifetimes and constants need not
   be. */
type One<T> = u32;
type Second<A, B> = Vec2<A>;
type Good<'a, T, const N: usize> = (T, i32);
type Projected<T> = <T as Iterator>::Item;

struct Vec2<T>(T, T);

/* Self has a lifetime that a constant's value may not depend on */
struct Entry<'a>(&'a u8);
impl<'a> Entry<'a> {
    const LENGTH: usize = 2;
    fn bytes(&self) -> [u8; Self::LENGTH] {
        [0; Self::LENGTH]
    }
}
struct Plain;
impl Plain {
    const LENGTH: usize = 2;
    fn bytes<'a>(&'a self) -> [u8; Self::LENGTH] {
        [0; Self::LENGTH]
    }
}

fn main() {}
