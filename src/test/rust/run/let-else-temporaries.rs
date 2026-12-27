/* What the value of a `let ... else` borrowed is given back before what is behind
   the else, and an impl may leave itself out from inside */
struct Adds<'a>(&'a mut u32);

impl<'a> Drop for Adds<'a> {
    fn drop(&mut self) {
        *self.0 += 10;
    }
}

struct Chosen;

impl Chosen {
    #![cfg(any())]
    const OTHER: Missing = Missing;
    fn number() -> u32 {
        1
    }
}

impl Chosen {
    #![cfg(all())]
    fn number() -> u32 {
        2
    }
}

fn added(from: u32) -> u32 {
    let mut n = from;
    let Adds(0) = Adds(&mut n) else {
        n += 1;
        return n;
    };
    n
}

fn main() {
    println!("{} {} {}", added(0), added(5), Chosen::number());
}
