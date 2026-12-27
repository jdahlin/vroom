/* From, Into and IntoIterator: called, by `?` and by `for` */

#[derive(Debug)]
enum Problem {
    Digit(NotDigit),
    Large(i64),
}
#[derive(Debug, Clone, Copy)]
struct NotDigit(char);
impl From<NotDigit> for Problem {
    fn from(d: NotDigit) -> Problem {
        Problem::Digit(d)
    }
}
impl From<i64> for Problem {
    fn from(n: i64) -> Problem {
        Problem::Large(n)
    }
}

fn digit(c: char) -> Result<i64, NotDigit> {
    match c.to_digit(10) {
        Some(d) => Ok(d as i64),
        None => Err(NotDigit(c)),
    }
}
fn limited(n: i64) -> Result<i64, i64> {
    if n > 1000 { Err(n) } else { Ok(n) }
}
fn number(text: &str) -> Result<i64, Problem> {
    let mut n = 0;
    for c in text.chars() {
        n = limited(n * 10 + digit(c)?)?;
    }
    Ok(n)
}
fn converted<A, B: From<A>, T>(r: Result<T, A>) -> Result<T, B> {
    Ok(r?)
}

struct Meters(f64);
impl From<i32> for Meters {
    fn from(x: i32) -> Meters {
        Meters(x as f64)
    }
}
fn metres(x: impl Into<Meters>) -> f64 {
    x.into().0
}

struct Bag {
    items: [i32; 3],
}
struct Walk {
    items: [i32; 3],
    at: usize,
}
impl Iterator for Walk {
    type Item = i32;
    fn next(&mut self) -> Option<i32> {
        if self.at == 3 {
            return None;
        }
        self.at += 1;
        Some(self.items[self.at - 1])
    }
}
impl IntoIterator for Bag {
    type Item = i32;
    type IntoIter = Walk;
    fn into_iter(self) -> Walk {
        Walk { items: self.items, at: 0 }
    }
}
impl<'a> IntoIterator for &'a Bag {
    type Item = i32;
    type IntoIter = Walk;
    fn into_iter(self) -> Walk {
        Walk { items: self.items, at: 1 }
    }
}
fn sum<I: IntoIterator<Item = i32>>(of: I) -> i32 {
    let mut s = 0;
    for x in of {
        s += x;
    }
    s
}

fn main() {
    println!("{:?} {:?}", number("123"), number("99999"));
    println!("{:?}", number("1x"));
    let r: Result<i32, Problem> = converted(Err::<i32, i64>(7));
    println!("{:?}", r);
    let d: Meters = 3.into();
    println!("{} {} {}", d.0, Meters::from(4).0, metres(5));
    let bag = Bag { items: [1, 2, 4] };
    for x in &bag {
        print!("{} ", x);
    }
    println!("{} {} {}", sum(&bag), sum(bag), sum(1..4));
}
