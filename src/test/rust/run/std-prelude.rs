/* rust-run-needs: std */
// what the 2021 edition's prelude adds
struct Even(u32);
impl TryFrom<u32> for Even {
    type Error = String;
    fn try_from(n: u32) -> Result<Self, String> {
        if n % 2 == 0 { Ok(Even(n)) } else { Err(format!("{n} is odd")) }
    }
}
struct Bag(Vec<i32>);
impl FromIterator<i32> for Bag {
    fn from_iter<I: IntoIterator<Item = i32>>(items: I) -> Self {
        Bag(items.into_iter().collect())
    }
}
fn main() {
    println!("{:?} {}", u8::try_from(30i32), u8::try_from(300i32).is_err());
    let e: Result<Even, _> = 7u32.try_into();
    println!("{:?} {}", e.err(), Even::try_from(8).unwrap().0);
    let bag: Bag = [3, 1, 2].into_iter().filter(|n| *n > 1).collect();
    println!("{:?}", bag.0);
    for name in [String::from("a"), String::from("b")] {
        println!("{}", name + "!");
    }
    for (i, n) in (&[5, 6]).into_iter().enumerate() {
        println!("{i} {n}");
    }
}
