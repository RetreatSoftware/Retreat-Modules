// The engine capability list: the only names a manifest's `requires` may use (port of capabilities.rs).
//
// One source of truth until the engine's contract library publishes its own. Adding a name is a minor change of
// `capability_list_version`; removing or renaming one is a major change of the engine contract.
#pragma once

#include <array>
#include <cstdint>
#include <string_view>

namespace retreat::modules_manifest {

inline constexpr std::uint32_t capability_list_version = 1;

// Sorted. Each is provided by the engine, never by a module.
inline constexpr std::array<std::string_view, 8> capabilities{
    "animation",   // clip playback and blending (`AnimationPlayback`)
    "audio",       // sound and music playback (`SoundPlayback`)
    "camera",      // `GameCamera`
    "input",       // input actions (`register_action`)
    "networking",  // server-authoritative netcode (net contract)
    "physics",     // `PhysicsBody` simulation
    "storage",     // `SaveStore` documents
    "ui",          // UI toolkit panels (`register_panel`)
};

[[nodiscard]] bool is_capability(std::string_view name);

}  // namespace retreat::modules_manifest
