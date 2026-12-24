/* #[derive(PartialOrd, Ord)]: variants first, then fields in order */
use std::cmp::Ordering;

#[derive(Debug, Clone, Copy, PartialEq, Eq, PartialOrd, Ord)]
enum Level {
    Low,
    High(i32),
    Named { a: u8, b: char },
}
#[derive(Debug, PartialEq, PartialOrd)]
struct Point {
    x: f64,
    y: f64,
}
#[derive(Debug, PartialEq, Eq, PartialOrd, Ord)]
struct Pair<T>(T, [T; 2]);
#[derive(PartialEq, Eq, PartialOrd, Ord)]
enum Signed {
    Below = -5,
    Above = 200,
}
#[derive(Debug, PartialEq, Eq, PartialOrd, Ord)]
struct Unit;
#[derive(PartialEq, Eq, PartialOrd, Ord)]
enum Only {
    One,
}
/* (its own order is used, not its fields') */
#[derive(PartialEq, Eq)]
struct Down(i32);
impl PartialOrd for Down {
    fn partial_cmp(&self, other: &Down) -> Option<Ordering> {
        Some(self.cmp(other))
    }
}
impl Ord for Down {
    fn cmp(&self, other: &Down) -> Ordering {
        other.0.cmp(&self.0)
    }
}
#[derive(PartialEq, Eq, PartialOrd, Ord)]
struct Mixed(u8, Down, &'static str);

fn main() {
    let l = [Level::Named { a: 1, b: 'x' }, Level::High(2), Level::Low, Level::High(-2)];
    for x in &l {
        for y in &l {
            print!("{:?} ", x.cmp(y));
        }
        println!();
    }
    let mut sorted = l;
    sorted.sort_unstable();
    println!("{:?}", sorted);
    let p = Point { x: 1.0, y: f64::NAN };
    let q = Point { x: 1.0, y: 2.0 };
    println!("{:?} {} {}", p.partial_cmp(&q), p < q, p >= q);
    println!("{:?} {}", q.partial_cmp(&Point { x: 1.0, y: 1.5 }), q > Point { x: 0.5, y: 9.0 });
    println!("{:?}", Pair(1, [2, 3]).cmp(&Pair(1, [2, 4])));
    println!("{:?}", Pair("b", ["a", "a"]).cmp(&Pair("a", ["z", "z"])));
    println!("{} {}", Signed::Below < Signed::Above, Signed::Above <= Signed::Below);
    println!("{:?} {:?}", Unit.cmp(&Unit), Only::One.cmp(&Only::One));
    println!("{}", Mixed(1, Down(3), "a") < Mixed(1, Down(2), "a"));
    println!("{}", Mixed(1, Down(3), "b") > Mixed(1, Down(3), "a"));
    println!("{:?} {}", Some(3).cmp(&None), Ok::<i32, i32>(5) < Err(1));
    println!("{:?} {}", (1, 'a').cmp(&(1, 'b')), (1, 2.5) < (1, 2.0));
    println!("{:?} {}", [1, 2].cmp(&[1, 3]), [1, 5] > [1, 3]);
}
