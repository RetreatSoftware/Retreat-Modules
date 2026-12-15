// The module in the preview app (retreat_preview/include/retreat_preview/preview.hpp).
#include "retreat_preview/preview.hpp"

#include "retreat_module_orbit_camera/module.hpp"

namespace retreat::preview {

void preview_orbit_camera(engine_api::App& app) {
    modules_orbit_camera::install_orbit_camera(app);
}

}  // namespace retreat::preview
