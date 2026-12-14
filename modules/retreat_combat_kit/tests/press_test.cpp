// Replaces `the_click_that_takes_the_cursor_is_not_an_attack` (press.rs).
#include "retreat_combat_kit/press.hpp"

#include <gtest/gtest.h>

namespace retreat::combat_kit {
namespace {

TEST(CombatPress, TheClickThatTakesTheCursorIsNotAnAttack) {
    PressMemory memory;
    EXPECT_EQ(memory.update(true, true), Press{});
    EXPECT_EQ(memory.update(true, true), Press{});
    EXPECT_EQ(memory.update(false, true), Press{});
    EXPECT_EQ(memory.update(true, true), (Press{.held = true, .pressed = true}));
    EXPECT_EQ(memory.update(true, true), (Press{.held = true, .pressed = false}));
}

}  // namespace
}  // namespace retreat::combat_kit
