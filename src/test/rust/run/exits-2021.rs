/* rust-run-edition: 2021 */
// exits.rs in the 2021 edition, where a block's last temporaries outlive it
struct D(i32);
impl Drop for D {
    fn drop(&mut self) {
        println!("-{}", self.0);
    }
}
impl D {
    fn g(&self) -> i32 {
        self.0
    }
    fn part(&self) -> Option<i32> {
        if self.0 > 0 {
            Some(self.0)
        } else {
            None
        }
    }
    fn count(&self) -> Count<'_> {
        Count { of: self, at: 0 }
    }
    fn with(self, n: i32, other: D) -> i32 {
        self.0 + n + other.0
    }
}
struct Count<'a> {
    of: &'a D,
    at: i32,
}
impl Iterator for Count<'_> {
    type Item = D;
    fn next(&mut self) -> Option<D> {
        self.at += 1;
        if self.at <= self.of.0 {
            Some(D(self.at * 100))
        } else {
            None
        }
    }
}
struct Three(D, i32, D);

// what the else block makes is not there where the pattern matches
fn other(n: i32) -> i32 {
    let _a = D(1);
    let Some(x) = D(n).part() else {
        let _b = D(2);
        return D(3).g();
    };
    x + D(4).g()
}
fn tail_of_other(n: i32) -> i32 {
    let Some(x) = D(n).part() else {
        return D(5).g();
    };
    for _ in 0..2 {
        let Some(_) = D(n - 1).part() else { continue };
        println!("here");
    }
    x
}

// what the head of a `for` makes ends with the loop
fn tail_for() {
    let _a = D(10);
    for d in D(2).count() {
        println!("in {}", d.0);
    }
}
fn left_for() -> Option<i32> {
    let _a = D(11);
    for d in D(3).count() {
        if d.0 == 100 {
            continue;
        }
        D(d.0 - 200).part()?;
        println!("not reached");
    }
    None
}
fn ident(a: D, n: i32, b: i32) -> D {
    println!("{n} {b}");
    a
}

// an operand goes before the temporaries around it
fn call(n: i32) -> Option<i32> {
    Some(ident(D(3), D(7).g(), D(n).part()?).0)
}
fn method(n: i32) -> Option<i32> {
    Some(D(20).with(D(21).g(), D(D(n).part()?)))
}
fn parts(n: i32) -> Option<i32> {
    let t = Three(D(30), D(31).g(), D(D(n).part()?));
    let u = (D(32), D(33).g(), [D(34), D(D(n - 1).part()?)]);
    let s = Three {
        2: D(35),
        1: D(36).g(),
        0: D(D(n - 2).part()?),
    };
    Some(t.0 .0 + u.0 .0 + s.0 .0 + t.1 + t.2 .0)
}
fn nested(n: i32) -> Option<i32> {
    let _l = D(40);
    Some(
        ident(
            D(41),
            D(42).g(),
            ident(D(43), D(44).g(), {
                let _m = D(45);
                D(n).part()?
            })
            .0,
        )
        .0,
    )
}
fn closure(n: i32) -> Option<i32> {
    let d = D(50);
    Some((move |a: D, m: i32| d.0 + a.0 + m)(
        D(51),
        D(52).g() + D(n).part()?,
    ))
}

fn main() {
    let Three {
        1: one,
        0: ref zero,
        2: ref two,
    } = Three(D(70), 71, D(72));
    println!("{one} {} {}", zero.0, two.0);
    println!("{} {}", other(6), other(0));
    println!(
        "{} {} {}",
        tail_of_other(1),
        tail_of_other(2),
        tail_of_other(0)
    );
    tail_for();
    println!("{:?}", left_for());
    let x = (
        (for d in D(1).count() {
            println!("{}", d.0)
        }),
        D(60),
    );
    println!("{}", x.1 .0);
    for n in 0..4 {
        println!("{:?} {:?}", call(n), method(n));
        println!("{:?}", parts(n));
        println!("{:?} {:?}", nested(n), closure(n));
    }
}
