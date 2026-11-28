//! A held button as presses: an attack acts when the button goes down (or while it stays down,
//! for repeating attacks), but never for the click that took the mouse cursor.

/// What a press remembers between ticks (a `Local` of a module's input system).
#[derive(Debug, Default, Clone, Copy)]
pub struct PressMemory {
    was_down: bool,
    cursor_was_wanted: bool,
    /// The button is down from the click that took the cursor.
    swallowed: bool,
}

impl PressMemory {
    /// `(held, pressed)` this tick for a button that is `down`, given whether the game wants the
    /// cursor now (pure). The click that asks for the cursor is neither.
    pub fn update(&mut self, down: bool, cursor_wanted: bool) -> (bool, bool) {
        if down && cursor_wanted && !self.cursor_was_wanted {
            self.swallowed = true;
        }
        self.cursor_was_wanted = cursor_wanted;
        self.swallowed &= down;
        let held = down && !self.swallowed;
        let pressed = held && !self.was_down;
        self.was_down = held;
        (held, pressed)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn the_click_that_takes_the_cursor_is_not_an_attack() {
        let mut memory = PressMemory::default();
        assert_eq!(memory.update(true, true), (false, false));
        assert_eq!(memory.update(true, true), (false, false));
        assert_eq!(memory.update(false, true), (false, false));
        assert_eq!(memory.update(true, true), (true, true));
        assert_eq!(memory.update(true, true), (true, false));
    }
}
