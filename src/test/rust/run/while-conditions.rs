// a jump in the condition of a `while`: the loop's own label is known there
struct D(i32);
impl Drop for D {
    fn drop(&mut self) {
        println!("-{}", self.0);
    }
}
impl D {
    fn below(&self, n: i32) -> bool {
        self.0 < n
    }
}

fn leaves() -> i32 {
    let mut n = 0;
    'w: while {
        let _d = D(n);
        if n == 3 {
            break 'w;
        }
        n < 9
    } {
        n += 1;
    }
    n
}

fn goes_on() -> i32 {
    let mut n = 0;
    'w: while {
        n += 1;
        if n % 2 == 0 {
            continue 'w;
        }
        D(n).below(6)
    } {
        println!("body {n}");
    }
    n
}

fn of_outer(o: Option<i32>) -> i32 {
    let mut n = 0;
    'a: loop {
        n += 1;
        while let Some(x) = if n > 2 { break 'a } else { o } {
            n += x;
            while D(n).below(2) && {
                loop {
                    break;
                }
                true
            } {
                n += 1;
            }
        }
    }
    n
}

fn always() -> i32 {
    'w: while { break 'w } {}
    7
}

fn main() {
    println!("{}", leaves());
    println!("{}", goes_on());
    println!("{} {}", of_outer(Some(1)), of_outer(None));
    println!("{}", always());
}
