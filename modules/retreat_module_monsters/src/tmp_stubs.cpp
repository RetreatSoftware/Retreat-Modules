// TEMPORARY: replaced by sounds.cpp, install_looks.cpp and commands_looks.cpp.
#include "commands.hpp"
#include "retreat_engine_api/app.hpp"
#include "systems.hpp"

namespace retreat::modules_monsters {
void count_chitters(engine_api::World&) {}
void play_monster_sounds(engine_api::World&) {}
void install_monster_looks(engine_api::App&) {}
#define STUB(name) \
    CommandResult name(World&, const CommandArgs& args) { return std::unexpected(args.failure("not ported yet")); }
STUB(freeze_command)
STUB(pose_command)
STUB(assert_clip_command)
STUB(assert_glow_command)
STUB(assert_body_command)
STUB(assert_telegraph_command)
STUB(assert_fragments_command)
STUB(assert_mark_command)
STUB(assert_marks_command)
STUB(assert_rocks_command)
STUB(assert_dust_command)
STUB(assert_crystals_command)
STUB(assert_shockwave_command)
}  // namespace retreat::modules_monsters
