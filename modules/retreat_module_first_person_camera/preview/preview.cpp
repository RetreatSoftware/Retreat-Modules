// Preview of retreat_module_first_person_camera: installs the module with its default numbers (scripts:
// scripts/verify/cpp_module_*.cmds).
#include "retreat_preview/preview.hpp"

#include "retreat_module_first_person_camera/module.hpp"

namespace retreat::preview {

void preview_first_person_camera(engine_api::App& app) {
    modules_first_person_camera::install_first_person_camera(app);
}

}  // namespace retreat::preview
