// Areas (crawler plan, phase 1): the loaded map's areas (MapAreas, map data: the safe city, dungeons with tier and
// maximum entry level) and which one each character is in. Port of the Rust `retreat_module_areas`.
//
// - Exactly one area per character (InArea, shared state): every tick a character in an area's rectangle is in that
//   area (area_for); one outside every rectangle (falling, between areas) keeps the area it had, and a new one outside
//   every area is in the home area; a pending PhysicsTeleport counts as where the character is. The rule runs the same
//   way on the server and on clients.
// - `areas.move <player> <area>` puts a character at a spawn point of another area (the one farthest from others, like
//   spawning). Decided where the game is decided; clients cannot send it (portals send, through their own rules).
// - This machine's player sees the name of its area at the top left (AreasConfig::show_area_name).
// - Interest (engine interest zones): where the game is decided, every replicated thing in the world (a moving body, or
//   an entity with a NetPose) gets the engine's NetInterestZone of the area it stands in (a character: its InArea),
//   and every player's character is its client's NetViewer; the engine then sends a client only what is in its
//   character's area and within AreasConfig::interest_radius of it. A thing outside every area keeps its last zone.
// - Test travel (until the portals): with AreasConfig::test_travel listed, a "Travel (test)" panel moves this
//   machine's character with `areas.travel_test <area>`, a player request clients may send.
// - Map pieces only where needed (scaling plan S1; on with AreasConfig::unload_unneeded_areas): fixed map pieces inside
//   an area are tagged with the engine's MapZone of that area, and ActiveMapZones is the areas this machine needs
//   (needed_areas): where the game is decided the home area, every character's area and every moving body's area; on
//   a network client its own character's area (home without one). Rules in zones.cpp.
// - Art only where needed (scaling plan S2; on with AreasConfig::stream_area_art): WantedArtZones is the own
//   character's area (home without one) plus the destination of every door within AreasConfig::art_preload_radius;
//   RequiredArtZones is the own character's area (the engine's loading screen holds the player until it is drawn).
//   Rules in art.cpp.
//
// Differences from the Rust module (C++ has no change detection): a body is looked at for map zones once, marked with
// the module's MapPieceChecked tag; and `areas.list` writes to stderr.
//
// The city and the dungeons are areas of one physics world for now; this module is the seam where areas later move to
// servers of their own.
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "retreat_engine_api/app.hpp"
#include "retreat_gameplay_api/area.hpp"

namespace retreat::modules_areas {

// A game changes these by inserting the resource before installing the module.
struct AreasConfig {
    // Show this machine's area name at the top left.
    bool show_area_name = true;
    // How far a client sees in its area (metres; empty: the whole area). Placeholder.
    std::optional<float> interest_radius = 60.0F;
    // Test travel buttons: (label, area id). Empty: no panel, and clients cannot travel.
    std::vector<std::pair<std::string, std::string>> test_travel{};
    // Keep map pieces of areas nobody needs out of physics and drawing (engine map zones). Off: every piece is always
    // present.
    bool unload_unneeded_areas = false;
    // Load each area's art only where this machine needs it and free it when it does not (engine art zones). Off: the
    // engine's default, every registered zone placed.
    bool stream_area_art = false;
    // How near a door (gate, portal, entrance, extraction spot) the own character's feet must be for the art of the
    // area it leads to to load ahead (metres). Placeholder.
    float art_preload_radius = 12.0F;

    [[nodiscard]] bool operator==(const AreasConfig&) const = default;
};

// The text widget with the area name.
inline constexpr std::string_view area_name_widget = "area_name";

// The panel of test travel buttons.
inline constexpr std::string_view travel_panel = "areas_travel_test";

// The area a character at `feet` is in, given the area it had (nullptr: none): the area whose rectangle holds it, else
// the one it had, else the home area. nullptr when the map has no areas. Pure.
[[nodiscard]] const gameplay_api::Area* area_for(const gameplay_api::MapAreas& areas, gameplay_api::Vec3 feet,
                                                 const gameplay_api::AreaId* had);

// Whose view decides the needed areas.
enum class ZoneRole : std::uint8_t {
    // The server, or a machine without a network: every character and moving thing counts.
    Authority,
    // A network client: only its own character counts.
    Client
};

// Area ids in id order (the type of the engine's ActiveMapZones set).
using AreaIdSet = std::set<std::string, std::less<>>;

// The areas this machine needs. Pure.
// - `home`: the home area's id, if the map has one.
// - `own_character`: the area of this machine's own character (a client's), if it has one.
// - `characters`: the area of every character (used by the authority).
// - `moving`: the area of every other moving body (used by the authority).
[[nodiscard]] AreaIdSet needed_areas(ZoneRole role, std::optional<std::string_view> home,
                                     std::optional<std::string_view> own_character,
                                     std::span<const std::string_view> characters,
                                     std::span<const std::string_view> moving);

// A door and the area it leads to: where it stands (feet height) and the destination area's id.
struct ArtDoor {
    gameplay_api::Vec3 position{};
    std::string leads_to{};
    [[nodiscard]] bool operator==(const ArtDoor&) const = default;
};

// The art areas this machine wants and requires.
struct ArtAreas {
    // MSVC's std::set marks its default and move constructors noexcept although they allocate; saying "may throw"
    // keeps bugprone-exception-escape quiet and true.
    ArtAreas() noexcept(false) = default;
    ArtAreas(const ArtAreas&) = default;
    ArtAreas(ArtAreas&&) noexcept(false) = default;
    ArtAreas& operator=(const ArtAreas&) = default;
    ArtAreas& operator=(ArtAreas&&) noexcept(false) = default;
    ~ArtAreas() = default;
    AreaIdSet wanted{};
    AreaIdSet required{};
    [[nodiscard]] bool operator==(const ArtAreas&) const = default;
};

// This machine's own character for the art rule: its area and feet.
struct OwnCharacter {
    // Points into the `MapAreas` area ids the caller holds; valid while that map is unchanged.
    std::string_view area{};
    gameplay_api::Vec3 feet{};
};

// The art rule of the module docs. Pure.
// - `home`: the home area's id, if the map has one.
// - `own`: this machine's own character, if it has one.
// - `doors`: every door of the map.
// - `radius`: how near a door the feet must be for its destination to load (metres, on the ground).
[[nodiscard]] ArtAreas wanted_art_areas(std::optional<std::string_view> home, const std::optional<OwnCharacter>& own,
                                        std::span<const ArtDoor> doors, float radius);

// Adds areas and the `areas.*` commands. Insert an AreasConfig first to change the numbers.
void install_areas(engine_api::App& app);

}  // namespace retreat::modules_areas
