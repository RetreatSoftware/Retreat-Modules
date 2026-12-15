#include "retreat_module_monsters/mode.hpp"

namespace retreat::modules_monsters {

std::string_view mode_word(Mode mode) {
    switch (mode) {
        case Mode::Idle:
            return "idle";
        case Mode::Notice:
            return "notice";
        case Mode::Chase:
            return "chase";
        case Mode::Back:
            return "back";
        case Mode::Windup:
            return "windup";
        case Mode::Recover:
            return "recover";
        case Mode::Return:
            return "return";
        case Mode::Special:
            return "special";
        case Mode::SpecialRecover:
            return "special_recover";
    }
    return "idle";
}

std::optional<Mode> mode_from_word(std::string_view word) {
    for (const Mode mode : {Mode::Idle, Mode::Notice, Mode::Chase, Mode::Back, Mode::Windup, Mode::Recover, Mode::Return,
                            Mode::Special, Mode::SpecialRecover}) {
        if (mode_word(mode) == word) {
            return mode;
        }
    }
    return std::nullopt;
}

}  // namespace retreat::modules_monsters
