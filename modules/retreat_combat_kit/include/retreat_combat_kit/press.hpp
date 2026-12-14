// A held button as presses (port of `press.rs`): an attack acts when the button goes down (or while it stays down,
// for repeating attacks), but never for the click that took the mouse cursor.
#pragma once

namespace retreat::combat_kit {

struct Press {
    bool held = false;
    bool pressed = false;
    [[nodiscard]] bool operator==(const Press&) const = default;
};

// What a press remembers between ticks (state of a module's input system; not rolled back).
class PressMemory {
public:
    // This tick for a button that is `down`, given whether the game wants the cursor now. The click that asks for
    // the cursor is neither held nor pressed.
    Press update(bool down, bool cursor_wanted);

private:
    bool was_down_ = false;
    bool cursor_was_wanted_ = false;
    // The button is down from the click that took the cursor.
    bool swallowed_ = false;
};

}  // namespace retreat::combat_kit
