// The module in the preview app (retreat_preview/include/retreat_preview/preview.hpp).
#include "retreat_preview/preview.hpp"

#include "retreat_module_match_rewards/module.hpp"

namespace retreat::preview {

void preview_match_rewards(engine_api::App& app) {
    modules_match_rewards::install_match_rewards(app);
}

}  // namespace retreat::preview
