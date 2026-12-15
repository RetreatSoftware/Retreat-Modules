// Preview of retreat_module_third_person_camera: installs the module with its default numbers (scripts:
// scripts/verify/cpp_module_*.cmds).
#include "retreat_preview/preview.hpp"

#include "retreat_module_third_person_camera/module.hpp"

namespace retreat::preview {

void preview_third_person_camera(engine_api::App& app) {
    modules_third_person_camera::install_third_person_camera(app);
}

}  // namespace retreat::preview
