#include "retreat_module_combat_hud/view.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <format>

namespace retreat::modules_combat_hud {

namespace {

// How much white a player's color gets in text, so dark colors read on a dark panel.
constexpr float lighten = 0.4F;

// One weapon's name and ammo: the magazine, and the reserve when it is limited.
std::string weapon_text(const gameplay_api::WeaponStatus& weapon, std::optional<std::uint32_t> reserve) {
    const std::string_view label = gameplay_api::weapon_label(weapon.kind);
    if (weapon.reload_ticks_left > 0) {
        return std::format("{} reloading", label);
    }
    const std::string extra = reserve ? std::format(" +{}", *reserve) : std::string();
    return std::format("{} {}/{}{}", label, weapon.ammo, weapon.magazine, extra);
}

}  // namespace

engine_api::SrgbColor readable(engine_api::SrgbColor color) {
    const auto lighter = [](float channel) { return channel + (1.0F - channel) * lighten; };
    return {lighter(color.r), lighter(color.g), lighter(color.b)};
}

HudView hud_view(const HudInput& input) {
    const bool alive = !input.health || input.health->is_alive();
    const gameplay_api::Inventory* inventory = input.inventory ? &*input.inventory : nullptr;
    const gameplay_api::ItemCatalog& catalog = input.catalog;
    HudView view;
    bool armed = false;
    if (input.weapons) {
        // Kind order, whatever order the weapons were received in.
        for (const gameplay_api::WeaponKind kind : gameplay_api::all_weapon_kinds) {
            const gameplay_api::WeaponStatus* weapon = input.weapons->of(kind);
            if (weapon == nullptr || !gameplay_api::owns_weapon(inventory, catalog, kind)) {
                continue;
            }
            armed = true;
            if (alive) {
                view.ammo.emplace_back(kind, weapon_text(*weapon, gameplay_api::reserve_of(inventory, catalog, kind)));
            }
        }
    }
    // Ammunition is read with its weapon and weapons by their ammunition: the lines of their own are the items to use.
    for (const auto& item : catalog.items) {
        if (item.kind.kind != gameplay_api::ItemKind::Kind::Heal || !alive || inventory == nullptr) {
            continue;
        }
        if (const std::uint32_t count = inventory->count(item.id); count > 0) {
            view.items.push_back(std::format("{} x{}", item.name, count));
        }
    }
    if (alive && !input.covered) {
        view.pickups = pickup_lines(input.taken, catalog);
    }
    view.crosshair = armed && alive && !input.covered;
    view.hit = input.hit && armed && !input.covered;
    if (input.health) {
        view.health = std::format("Health {}", input.health->current());
    }
    if (input.respawn && !input.covered) {
        // Whole seconds, rounded up: "1" until the respawn happens.
        const double step = static_cast<double>(input.timestep_ns) / 1.0e9;
        const double seconds = std::max(std::ceil(step * static_cast<double>(input.respawn->ticks_left)), 1.0);
        view.respawn = std::format("Respawn in {}", static_cast<std::uint64_t>(seconds));
    }
    return view;
}

std::vector<std::string> pickup_lines(const std::vector<gameplay_api::ItemStack>& taken,
                                      const gameplay_api::ItemCatalog& catalog) {
    std::vector<std::string> lines;
    for (const auto& item : catalog.items) {
        std::uint32_t count = 0;
        for (const auto& stack : taken) {
            count += stack.item == item.id ? stack.count : 0U;
        }
        if (count > 0) {
            lines.push_back(std::format("+{} {}", count, item.name));
        }
    }
    return lines;
}

}  // namespace retreat::modules_combat_hud
