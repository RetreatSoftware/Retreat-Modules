// The module preview of the loot: what lies at the arena map's pickup spots (health, rifle rounds, rockets, the
// launcher) and what the dead leave. A kind exists only when the catalog has its items, so install it after `inventory`
// and `projectile_launcher`. Sounds stay off: the preview has no sound files.
#include "retreat_preview/preview.hpp"

#include <algorithm>
#include <optional>
#include <utility>

#include "retreat_engine_api/app.hpp"
#include "retreat_gameplay_api/item.hpp"
#include "retreat_module_loot/config.hpp"
#include "retreat_module_loot/module.hpp"

namespace retreat::preview {

namespace {

// Adds `kind` when the catalog has every item it holds.
void add_kind(modules_loot::LootConfig& config, const gameplay_api::ItemCatalog& catalog,
              modules_loot::PickupKind kind) {
    const bool known = std::ranges::all_of(
        kind.contents, [&catalog](const auto& stack) { return catalog.get(stack.first) != nullptr; });
    if (known) {
        config.kinds.push_back(std::move(kind));
    }
}

}  // namespace

void preview_loot(engine_api::App& app) {
    const auto& catalog = app.world().init_resource<gameplay_api::ItemCatalog>();
    modules_loot::LootConfig config;
    add_kind(config, catalog,
             {.kind = "health",
              .contents = {{{.value = "health_kit"}, 1}},
              .respawn_seconds = 15.0F,
              .look = {.color = {0.1F, 0.9F, 0.2F}, .size = {0.45F, 0.45F, 0.45F}},
              .sound = std::nullopt});
    add_kind(config, catalog,
             {.kind = "ammo",
              .contents = {{{.value = "rifle_ammo"}, 30}},
              .respawn_seconds = 15.0F,
              .look = {.color = {1.0F, 0.85F, 0.1F}, .size = {0.55F, 0.25F, 0.4F}},
              .sound = std::nullopt});
    add_kind(config, catalog,
             {.kind = "rockets",
              .contents = {{{.value = "rockets"}, 4}},
              .respawn_seconds = 20.0F,
              .look = {.color = {1.0F, 0.4F, 0.05F}, .size = {0.65F, 0.22F, 0.22F}},
              .sound = std::nullopt});
    add_kind(config, catalog,
             {.kind = "launcher",
              .contents = {{{.value = "launcher"}, 1}, {{.value = "rockets"}, 4}},
              .respawn_seconds = 30.0F,
              .look = {.color = {0.75F, 0.2F, 1.0F}, .size = {1.1F, 0.28F, 0.28F}},
              .sound = std::nullopt});
    config.reach = 0.9F;
    config.drop_seconds = 20.0F;
    config.drop_look = {.color = {0.95F, 0.95F, 0.95F}, .size = {0.3F, 0.3F, 0.3F}};
    app.world().insert_resource(config);
    modules_loot::install_loot(app);
}

}  // namespace retreat::preview
