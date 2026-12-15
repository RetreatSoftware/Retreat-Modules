#include "retreat_module_first_person_camera/module.hpp"

#include <string>

#include "internal.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/render_smoothing.hpp"
#include "retreat_gameplay_api/contract.hpp"

namespace retreat::modules_first_person_camera {

void install_first_person_camera(engine_api::App& app) {
    namespace api = engine_api;
    gameplay_api::add_gameplay_contract(app);
    if (const auto checked = app.world().init_resource<FirstPersonConfig>().validate(); !checked) {
        throw api::FatalError("invalid FirstPersonConfig: " + checked.error());
    }
    api::register_command(app, "first_person.follow", "first_person.follow <camera> [player]", &follow_command);
    api::register_command(app, "first_person.stop", "first_person.stop <camera>", &stop_command);
    api::register_command(app, "assert.first_person_eyes", "assert.first_person_eyes <camera>", &assert_eyes_command);
    const std::string drawn(api::drawn_pose_systems_set);
    app.add_system(api::Schedule::Update,
                   api::system_desc("first_person_camera.track", &track_drawn_poses, {}, {drawn}));
    app.add_system(api::Schedule::Update, api::system_desc("first_person_camera.place", &place_cameras, {drawn}));
}

}  // namespace retreat::modules_first_person_camera
