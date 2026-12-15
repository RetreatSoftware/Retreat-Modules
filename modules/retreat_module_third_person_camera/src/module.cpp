#include "retreat_module_third_person_camera/module.hpp"

#include <string>

#include "internal.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/input_actions.hpp"
#include "retreat_engine_api/render_smoothing.hpp"
#include "retreat_gameplay_api/contract.hpp"
#include "retreat_module_third_person_camera/placement.hpp"

namespace retreat::modules_third_person_camera {

void install_third_person_camera(engine_api::App& app) {
    namespace api = engine_api;
    gameplay_api::add_gameplay_contract(app);
    if (const auto checked = app.world().init_resource<ShoulderConfig>().validate(); !checked) {
        throw api::FatalError("invalid ShoulderConfig: " + checked.error());
    }
    api::register_command(app, "shoulder.follow", "shoulder.follow <camera> [player]", &follow_command);
    api::register_command(app, "shoulder.stop", "shoulder.stop <camera>", &stop_command);
    api::register_command(app, "shoulder.swap", "shoulder.swap", &swap_command);
    api::register_command(app, "assert.shoulder_distance",
                          "assert.shoulder_distance <camera> <least metres> <most metres>", &assert_distance_command);
    api::register_action(app,
                         {.id = "shoulder_swap", .command_line = "shoulder.swap", .default_keys = {api::InputKey::Q}});
    const std::string drawn(api::drawn_pose_systems_set);
    app.add_system(api::Schedule::Update,
                   api::system_desc("third_person_camera.track", &track_drawn_poses, {}, {drawn}));
    app.add_system(api::Schedule::Update, api::system_desc("third_person_camera.place", &place_cameras, {drawn}));
}

}  // namespace retreat::modules_third_person_camera
