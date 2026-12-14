#include "retreat_combat_kit/press.hpp"

namespace retreat::combat_kit {

Press PressMemory::update(bool down, bool cursor_wanted) {
    if (down && cursor_wanted && !cursor_was_wanted_) {
        swallowed_ = true;
    }
    cursor_was_wanted_ = cursor_wanted;
    swallowed_ = swallowed_ && down;
    const bool held = down && !swallowed_;
    const bool pressed = held && !was_down_;
    was_down_ = held;
    return Press{.held = held, .pressed = pressed};
}

}  // namespace retreat::combat_kit
