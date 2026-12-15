// Which monsters count as fighting (Rust `fighting.rs`): the contract's `Fighting` mark drives the music.
#pragma once

#include "retreat_module_monsters/mode.hpp"

namespace retreat::modules_monsters {

// Whether a living monster in `mode` is fighting: anything but resting or walking home. Pure.
[[nodiscard]] constexpr bool is_fighting(Mode mode) {
    return mode != Mode::Idle && mode != Mode::Return;
}

}  // namespace retreat::modules_monsters
