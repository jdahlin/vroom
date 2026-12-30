/* rust-run-edition: 2024 */
/* Large values: a parameter is where it was passed, an argument is passed from where
it is, and a slot has one value after the other.  Each is still its own. */

#[derive(Clone, Copy, PartialEq)]
struct Large([u64; 512]);

struct Owner {
    of: Large,
    dropped: *mut u64,
}

impl Drop for Owner {
    fn drop(&mut self) {
        assert!(self.of.is(self.of.0[0]));
        unsafe { *self.dropped = *self.dropped * 10 + self.of.0[0] }
    }
}

impl Large {
    fn is(&self, n: u64) -> bool {
        self.0[0] == n && self.0[255] == n && self.0[511] == n
    }
    fn me(&self) -> &Large {
        self
    }
}

#[inline(never)]
fn make(n: u64) -> Large {
    Large([n; 512])
}

#[inline(never)]
fn own(n: u64, dropped: *mut u64) -> Owner {
    Owner {
        of: make(n),
        dropped,
    }
}

/* (what is called may do what it likes with it) */
#[inline(never)]
fn change(mut a: Large) -> u64 {
    let n = a.0[0];
    assert!(a.is(n));
    a.0 = [99; 512];
    assert!(a.is(99));
    n
}

#[inline(never)]
fn both(a: Large, b: Large) -> u64 {
    assert!(a.is(a.0[0]) && b.is(b.0[0]));
    a.0[0] * 10 + b.0[0]
}

#[inline(never)]
fn first(a: Large, _: ()) -> u64 {
    a.0[0]
}

#[inline(never)]
fn first_owned(a: Owner, _: ()) -> u64 {
    a.of.0[0]
}

#[inline(never)]
fn swapped(a: Large, b: Large) -> (Large, Large) {
    (b, a)
}

fn arguments() {
    let mut a = make(1);
    assert!(change(a) == 1 && a.is(1));
    assert!(both(a, a) == 11 && a.is(1));
    /* the first is read before the second changes it */
    assert!(first(a, a = make(2)) == 1 && a.is(2));
    assert!(
        both(a, {
            a.0 = [3; 512];
            a
        }) == 23
    );
    a = swapped(a, make(4)).0;
    assert!(a.is(4));
    let (b, c) = swapped(a, make(5));
    assert!(b.is(5) && c.is(4));
    let f = move |b: Large| both(a, b);
    assert!(f(make(6)) == 46 && f(c) == 44);
    let mut dropped = 0;
    let mut o = own(1, &mut dropped);
    let p: *mut u64 = o.dropped;
    assert!(first_owned(o, o = own(2, p)) == 1);
    assert!(dropped == 1 && o.of.is(2));
    for n in 3..6 {
        assert!(first_owned(o, ()) == n - 1);
        o = own(n, p);
    }
    drop(o);
    assert!(dropped == 12345);
}

fn temporaries(c: bool) {
    /* those of a `let` stay, those of a statement go */
    let a = &make(1);
    let b = {
        let _x = make(2);
        &make(3)
    };
    let d = if c { &make(4) } else { &make(5) };
    let e = match c {
        true => {
            change(make(7));
            &make(6)
        }
        false => a,
    };
    let f = (&make(8), change(make(9)));
    let g = make(10).me().0[511] + change(make(1));
    change(make(20));
    let h = Some(&make(11));
    change(make(21));
    assert!(a.is(1) && b.is(3) && d.is(4) && e.is(6) && f.0.is(8) && f.1 == 9);
    assert!(g == 11 && h.unwrap().is(11));
    let i;
    {
        i = make(12);
        change(make(22));
    }
    assert!(i.is(12) && *make(13).me() == make(13));
    let late: Large;
    if c {
        change(make(23));
        late = make(14);
    } else {
        late = make(15);
    }
    change(make(24));
    assert!(late.is(14));
}

fn guards(of: (Option<Large>, Option<Large>), at: u64) -> u64 {
    let mut dropped = 0;
    let found = match of {
        (Some(x), _) | (_, Some(x))
            if {
                let y = make(at);
                change(make(0));
                y == x
            } =>
        {
            let kept = own(x.0[0], &mut dropped);
            let copy = make(1);
            change(copy) + kept.of.0[0]
        }
        (Some(x), None) => {
            let z = make(3);
            both(x, z)
        }
        _ => {
            let w = make(7);
            w.0[9]
        }
    };
    found * 100 + dropped
}

fn loops() {
    let mut sum = 0;
    let mut last = make(0);
    for n in 0..5 {
        let a = make(n);
        let b = make(n + 1);
        if n == 3 {
            let c = make(30);
            assert!(a.is(3) && c.is(30));
            continue;
        }
        let c = make(40);
        assert!(last.is(n.saturating_sub((n == 4) as u64 + 1)) || n == 0);
        assert!(a.is(n) && b.is(n + 1) && c.is(40));
        last = a;
        sum += both(a, b);
    }
    assert!(last.is(4) && sum == 1 + 12 + 23 + 45);
    let found = loop {
        let a = make(sum);
        if sum > 83 {
            break a;
        }
        sum += change(make(1));
    };
    assert!(found.is(84));
}

/* ---- the stack ---- */

#[inline(never)]
fn here() -> usize {
    let x = 0u8;
    &x as *const u8 as usize
}

#[inline(never)]
fn bottom(a: Large) -> usize {
    here() + (a.0[0] as usize) * 0
}

#[inline(never)]
fn through(a: Large) -> usize {
    bottom(a)
}

#[inline(never)]
fn one_by_one(c: bool) -> usize {
    let mut low = through(make(1));
    low = low.min(through(make(2)));
    if c {
        let x = make(3);
        low = low.min(through(x));
    } else {
        let y = make(4);
        low = low.min(through(y));
    }
    {
        let z = make(5);
        low = low.min(through(z));
    }
    let w = through(make(6));
    let v = through(make(7));
    low.min(w).min(v)
}

fn main() {
    arguments();
    temporaries(true);
    assert!(guards((Some(make(1)), Some(make(2))), 1) == 201);
    assert!(guards((Some(make(1)), Some(make(2))), 2) == 302);
    assert!(guards((Some(make(4)), None), 2) == 4300);
    assert!(guards((None, None), 2) == 700);
    loops();
    /* 4096 bytes each: not one for every value there was */
    let used = here() - one_by_one(true);
    assert!(used < 12 * 4096);
}
