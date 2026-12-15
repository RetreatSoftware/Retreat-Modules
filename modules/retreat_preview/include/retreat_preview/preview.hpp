// The module preview app's registry. `retreat_module_<id>/preview/preview.cpp` defines
// `void retreat::preview::preview_<id>(engine_api::App&)`: it installs the module and whatever config or demo setup its
// scripts need. A run selects modules with `--modules a,b`, `?modules=a,b` or its script's `# modules: a,b` line, and
// they install in that order.
#pragma once

#include <string_view>
#include <vector>

#include "retreat_engine_api/app.hpp"

namespace retreat::preview {

struct Preview {
    std::string_view id;
    void (*install)(engine_api::App& app);
};

// Every module that has a preview file, by id. Generated at configure time.
[[nodiscard]] const std::vector<Preview>& all_previews();

}  // namespace retreat::preview
