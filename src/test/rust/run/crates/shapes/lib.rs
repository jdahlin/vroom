/* a crate that uses another one, with a module in a file of its own */
mod area;

pub use area::Area;
pub use text::Length as Measured;

#[derive(Debug, Clone, PartialEq)]
pub struct Square {
    pub side: u32,
    made: u32,
}

static mut MADE: u32 = 0;

impl Square {
    pub fn new(side: u32) -> Self {
        let made = unsafe {
            MADE += 1;
            MADE
        };
        Square { side, made }
    }
    pub fn number(&self) -> u32 {
        self.made
    }
}

impl text::Length for Square {
    fn length(&self) -> usize {
        self.side as usize
    }
}

pub fn largest<T: Area + Copy>(all: &[T]) -> Option<T> {
    let mut found: Option<T> = None;
    for &one in all {
        let is_larger = match found {
            Some(best) => one.area() > best.area(),
            None => true,
        };
        if is_larger {
            found = Some(one);
        }
    }
    found
}

pub fn voice() -> &'static str {
    if cfg!(feature = "loud") {
        "the condition of another crate"
    } else {
        text::voice()
    }
}
