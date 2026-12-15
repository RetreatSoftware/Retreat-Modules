// Preview of retreat_module_player_spawn: installs the module and gives the scene one spawn point, because no arena map
// is loaded here (scripts: scripts/verify/cpp_module_*.cmds).
#include "retreat_preview/preview.hpp"

#include "retreat_gameplay_api/spawn.hpp"
#include "retreat_module_player_spawn/module.hpp"

namespace retreat::preview {

void preview_player_spawn(engine_api::App& app) {
    modules_player_spawn::install_player_spawn(app);
    app.world().resource<gameplay_api::SpawnPoints>().points = {{.feet = {3.0F, 0.0F, 3.0F}, .yaw = 0.0F},
                                                                {.feet = {-3.0F, 0.0F, 3.0F}, .yaw = 0.0F}};
}

}  // namespace retreat::preview
