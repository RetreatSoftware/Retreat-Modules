// The Engine Sandbox plus the selected modules (see retreat_preview/preview.hpp).
#include <algorithm>
#include <stdexcept>
#include <string>
#include <vector>

#include "retreat_engine_core/launch_options.hpp"
#include "retreat_engine_platform/platform.hpp"
#include "retreat_engine_sandbox/sandbox.hpp"
#include "retreat_preview/preview.hpp"

namespace {

const retreat::preview::Preview& find_preview(const std::string& id) {
    const auto& all = retreat::preview::all_previews();
    const auto found = std::ranges::find(all, id, &retreat::preview::Preview::id);
    if (found != all.end()) {
        return *found;
    }
    std::string known;
    for (const auto& preview : all) {
        known += std::string(" ") + std::string(preview.id);
    }
    throw std::invalid_argument("module preview: no module `" + id + "` has a preview; known:" + known +
                                " (add modules/retreat_module_" + id + "/preview/preview.cpp)");
}

void add_preview_plugins(retreat::engine_api::App& app) {
    const std::vector<std::string> modules = app.world().resource<retreat::engine_core::LaunchOptions>().modules;
    // The menu module takes the place of the sandbox's stand-in menu.
    const bool has_menu_module = std::ranges::find(modules, "menu") != modules.end();
    retreat::engine_sandbox::install_sandbox(app, {.demo_menu = !has_menu_module});
    for (const std::string& id : modules) {
        find_preview(id).install(app);
    }
}

}  // namespace

int main(int argc, char** argv) {
    return retreat::engine_platform::launch(argc, argv, "Retreat Module Preview", &add_preview_plugins);
}
