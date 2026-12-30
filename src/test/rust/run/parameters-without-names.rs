/* rust-run-edition: 2015 */
/* A trait's function may leave out its parameters' names until 2018, a tuple's
   too (reference.items.associated.fn.params.edition2018). */
trait Unnamed {
    fn unit(()) -> u8;
    fn tuple((u8, u8), (u8, u8)) -> u8;
    fn array([u8; 2], &u8) -> u8;
}

struct S;

impl Unnamed for S {
    fn unit(_: ()) -> u8 {
        1
    }
    fn tuple((a, b): (u8, u8), (c, d): (u8, u8)) -> u8 {
        a + b + c + d
    }
    fn array(a: [u8; 2], b: &u8) -> u8 {
        a[0] + *b
    }
}

fn main() {
    assert!(S::unit(()) == 1);
    assert!(S::tuple((1, 2), (3, 4)) == 10);
    assert!(S::array([5, 6], &7) == 12);
}
