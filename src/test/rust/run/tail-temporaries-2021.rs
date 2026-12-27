/* rust-run-needs: core */
/* rust-run-edition: 2021 */
// a block's last temporaries outlive its variables until the 2024 edition, and
// those of an `if let` its else
use std::cell::RefCell;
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
    fn lend(&self) -> &D {
        self
    }
    fn part(&self) -> Option<i32> {
        if self.0 > 0 {
            Some(self.0)
        } else {
            None
        }
    }
}
struct Reset<'a>(&'a RefCell<i32>);
impl Drop for Reset<'_> {
    fn drop(&mut self) {
        match self.0.try_borrow_mut() {
            Ok(mut n) => *n = 0,
            Err(_) => println!("borrowed"),
        }
    }
}

fn body(d: D) -> i32 {
    let _a = D(1);
    D(2).g() + d.0
}
fn chosen(c: bool) -> i32 {
    let _a = D(3);
    if c {
        let _b = D(4);
        D(5).g()
    } else {
        D(6).lend().g()
    }
}
fn asked(n: i32) -> Option<i32> {
    let _a = D(7);
    Some(D(n).part()? + D(8).part()?)
}
fn matched(n: i32) -> i32 {
    let _a = D(10);
    match D(n).g() {
        11 => {
            let _b = D(12);
            D(13).g()
        }
        n => n,
    }
}
fn made() -> D {
    let _a = D(14);
    D(D(15).g() + 100)
}
fn cell(c: &RefCell<i32>) -> i32 {
    let _r = Reset(c);
    *c.borrow() + 1
}
fn pair() -> (i32, D) {
    let _a = D(16);
    (D(17).g(), D(18))
}

fn main() {
    println!("{}", body(D(0)));
    println!("{} {}", chosen(true), chosen(false));
    println!("{:?} {:?}", asked(9), asked(0));
    println!("{} {}", matched(11), matched(5));
    println!("{}", made().0);
    let c = RefCell::new(5);
    println!("{} {}", cell(&c), c.borrow());
    println!("{}", pair().1 .0);
    let x = {
        let _b = D(20);
        D(21).g()
    } + {
        let _b = D(22);
        D(23).g()
    };
    println!("{x}");
    let f = |n| {
        let _c = D(24);
        D(n).g()
    };
    println!("{}", f(25));
    // the scrutinee of `if let`, in a loop too
    for i in 0..3 {
        if let Some(1) = D(i).part() {
            println!("one");
        } else if let Some(n) = D(i + 30).part() {
            println!("else {n}");
        }
        println!("next");
    }
    let mut left = 2;
    while let Some(n) = D(left).part() {
        println!("while {n}");
        left -= 1;
    }
    let y = loop {
        let _d = D(40);
        break {
            let _e = D(41);
            D(42).g()
        };
    };
    println!("{y}");
    let kept = {
        let _f = D(43);
        &D(44)
    };
    println!("{}", kept.0);
    {
        let _g = D(45);
        D(46).lend()
    };
    if {
        let _h = D(47);
        D(48).g() == 48
    } {
        println!("end");
    }
}
