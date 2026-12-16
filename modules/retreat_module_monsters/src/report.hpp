// Where the module says a data problem that does not stop the game (the Rust `error!`).
#pragma once

#include <cstdio>
#include <string>

namespace retreat::modules_monsters {

inline void report_problem(const std::string& text) {
    std::fputs(("monsters: " + text + "\n").c_str(), stderr);
}

}  // namespace retreat::modules_monsters
