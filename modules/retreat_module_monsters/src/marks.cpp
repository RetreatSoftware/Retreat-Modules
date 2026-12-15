// The pure drawing rules of a special's telegraph parts (port of `circle_parts`, `box_parts`, `mark_parts`,
// `shown_special` and `special_seconds` in `special.rs`).
#include "retreat_module_monsters/marks.hpp"

#include <format>

#include "retreat_coresdk_math/quat.hpp"
#include "retreat_coresdk_math/scalar.hpp"
#include "retreat_coresdk_math/vec2.hpp"
#include "retreat_module_monsters/special_effects.hpp"
#include "retreat_module_monsters/special_rules.hpp"

namespace retreat::modules_monsters {

namespace {

namespace math = coresdk_math;
using engine_api::BoxVisual;
using engine_api::CrystalVisual;
using engine_api::DiscVisual;
using engine_api::GroundRectVisual;
using engine_api::Transform;
using Kind = PartVisual::Kind;

// A mark lies this far above the floor, its cracks a little higher; a crack is this tall.
constexpr float mark_lift = 0.03F;
constexpr float crack_lift = 0.045F;
constexpr float crack_height = 0.02F;
// The rim is drawn more solid than the circle.
constexpr float rim_opacity_factor = 3.0F;
// A box area's flash and its growing fill are drawn more solid than its fill.
constexpr float box_flash_opacity_factor = 2.5F;
constexpr float box_growing_opacity_factor = 1.6F;

constexpr Vec3 up{0.0F, 1.0F, 0.0F};

Vec3 rgb(const Color3& color) {
    return {color[0], color[1], color[2]};
}

// Bevy's `Transform::from_translation(translation).with_rotation(rotation)`.
Transform placed(Vec3 translation, Quat rotation) {
    Transform transform;
    transform.translation = translation;
    transform.rotation = rotation;
    return transform;
}

Transform placed(Vec3 translation) {
    return placed(translation, Quat{});
}

// The parts of a box area before or after its hit.
std::vector<MarkPart> box_parts_of(const MonsterSpecial& special, Vec3 feet, Vec3 spot, float seconds) {
    const float yaw = special_box_yaw(feet, spot);
    const float since = seconds - special.hit_seconds;
    if (since < 0.0F) {
        const float progress = seconds / special.hit_seconds;
        return box_parts(special.telegraph, spot, yaw, special.area.length, special.area.width, progress, std::nullopt);
    }
    if (since < box_flash_seconds) {
        const float flash = 1.0F - since / box_flash_seconds;
        return box_parts(special.telegraph, spot, yaw, special.area.length, special.area.width, 1.0F, flash);
    }
    return {};
}

// The parts of a shockwave before or after its hit.
std::vector<MarkPart> shockwave_parts(const MonsterSpecial& special, Vec3 spot, float seconds) {
    const MonsterShockwave& wave = special.area.wave;
    const float since = seconds - special.hit_seconds;
    if (since < 0.0F) {
        const float progress = seconds / special.hit_seconds;
        return circle_parts(special.telegraph, 0, spot, special.radius, progress);
    }
    const std::optional<float> front = shockwave_front(wave, special.radius, since);
    if (!front || *front <= wave.width * 0.25F) {
        return {};
    }
    const float fade = 1.0F - 0.6F * *front / special.radius;
    const DiscVisual ring{.radius = *front,
                          .inner_radius = math::max_of(*front - wave.width, *front * 0.05F),
                          .color = rgb(wave.color),
                          .opacity = math::clamp(wave.opacity * fade, 0.0F, 1.0F)};
    return {MarkPart{.name = "mark_0_shockwave",
                     .transform = placed(spot + up * crack_lift),
                     .visual = PartVisual::of_disc(Kind::Ring, ring)}};
}

// The rockfall and crystals of spot `index` (hit at `hit`) and, before its hit, its circle.
void add_circle_spot(std::vector<MarkPart>& parts, const MonsterSpecial& special, std::size_t index, Vec3 spot,
                     float seconds) {
    const MonsterMarkTelegraph& telegraph = special.telegraph;
    const float hit = spot_hit_seconds(special, index);
    if (telegraph.rockfall) {
        const MonsterRockfall& rockfall = *telegraph.rockfall;
        if (const auto dust = impact_dust(rockfall, special.radius, seconds, hit)) {
            parts.push_back({.name = std::format("mark_{}_dust", index),
                             .transform = placed(spot + up * mark_lift),
                             .visual = PartVisual::of_disc(Kind::Dust, DiscVisual{.radius = dust->radius,
                                                                                  .inner_radius = 0.0F,
                                                                                  .color = rgb(rockfall.dust_color),
                                                                                  .opacity = dust->opacity})});
        }
        std::vector<RockPiece> rocks = falling_rocks(rockfall, special.radius, seconds, hit);
        for (const RockPiece& piece : impact_debris(rockfall, special.radius, seconds, hit)) {
            rocks.push_back(piece);
        }
        for (std::size_t rock = 0; rock < rocks.size(); ++rock) {
            const RockPiece& piece = rocks[rock];
            const BoxVisual visual{.size = piece.size, .color = rgb(rockfall.color), .glow = 0.0F};
            parts.push_back({.name = std::format("mark_{}_rock_{}", index, rock),
                             .transform = placed(spot + piece.offset, piece.rotation),
                             .visual = PartVisual::of_box(piece.main ? Kind::Rock : Kind::Chip, visual)});
        }
    }
    if (telegraph.crystals) {
        const MonsterCrystals& crystals = *telegraph.crystals;
        const std::vector<RockPiece> pieces = rising_crystals(crystals, special.radius, seconds - hit);
        for (std::size_t crystal = 0; crystal < pieces.size(); ++crystal) {
            const RockPiece& piece = pieces[crystal];
            parts.push_back({.name = std::format("mark_{}_crystal_{}", index, crystal),
                             .transform = placed(spot + piece.offset, piece.rotation),
                             .visual = PartVisual::of_crystal(CrystalVisual{
                                 .size = piece.size, .color = rgb(crystals.color), .glow = crystals.glow})});
        }
    }
    if (seconds < hit) {
        const float progress = seconds / hit;
        for (MarkPart& part : circle_parts(telegraph, index, spot, special.radius, progress)) {
            parts.push_back(std::move(part));
        }
    }
}

}  // namespace

PartVisual PartVisual::of_disc(Kind kind, engine_api::DiscVisual disc) {
    PartVisual visual;
    visual.kind = kind;
    visual.disc = disc;
    return visual;
}

PartVisual PartVisual::of_box(Kind kind, engine_api::BoxVisual box) {
    PartVisual visual;
    visual.kind = kind;
    visual.box = box;
    return visual;
}

PartVisual PartVisual::of_rect(Kind kind, engine_api::GroundRectVisual rect) {
    PartVisual visual;
    visual.kind = kind;
    visual.rect = rect;
    return visual;
}

PartVisual PartVisual::of_crystal(engine_api::CrystalVisual crystal) {
    PartVisual visual;
    visual.kind = Kind::Crystal;
    visual.crystal = crystal;
    return visual;
}

std::optional<float> special_seconds(const MonsterAnimator* animator) {
    return animator != nullptr ? animator->special_seconds : std::nullopt;
}

std::vector<MarkPart> circle_parts(const MonsterMarkTelegraph& telegraph, std::size_t index, Vec3 spot, float radius,
                                   float progress) {
    const Vec3 color = rgb(telegraph.color);
    const Transform ground = placed(spot + up * mark_lift);
    std::vector<MarkPart> parts{
        MarkPart{.name = std::format("mark_{}_circle", index),
                 .transform = ground,
                 .visual = PartVisual::of_disc(
                     Kind::Circle,
                     DiscVisual{.radius = radius, .inner_radius = 0.0F, .color = color, .opacity = telegraph.opacity})},
        MarkPart{.name = std::format("mark_{}_rim", index),
                 .transform = ground,
                 .visual = PartVisual::of_disc(
                     Kind::Rim, DiscVisual{.radius = radius,
                                           .inner_radius = radius - telegraph.rim,
                                           .color = color,
                                           .opacity = math::min_of(telegraph.opacity * rim_opacity_factor, 1.0F)})},
    };
    const std::vector<CrackPiece> cracks = mark_cracks(telegraph, radius, progress);
    for (std::size_t crack = 0; crack < cracks.size(); ++crack) {
        const CrackPiece& piece = cracks[crack];
        parts.push_back({.name = std::format("mark_{}_crack_{}", index, crack),
                         .transform = placed(spot + up * crack_lift + piece.middle, rotation_y(piece.yaw)),
                         .visual = PartVisual::of_box(
                             Kind::Crack, BoxVisual{.size = Vec3{telegraph.crack_width, crack_height, piece.length},
                                                    .color = rgb(telegraph.crack_color),
                                                    .glow = telegraph.crack_glow})});
    }
    return parts;
}

std::vector<MarkPart> box_parts(const MonsterMarkTelegraph& telegraph, Vec3 spot, float yaw, float length, float width,
                                float progress, std::optional<float> flash) {
    const Vec3 color = rgb(telegraph.color);
    const Quat turn = rotation_y(yaw);
    const auto at = [&](Vec3 offset, float lift) {
        return placed(spot + math::rotate(turn, offset) + up * lift, turn);
    };
    const auto rect = [&](math::Vec2 size, float opacity) {
        return GroundRectVisual{.size = size, .color = color, .opacity = math::min_of(opacity, 1.0F)};
    };
    if (flash) {
        return {MarkPart{
            .name = "mark_0_flash",
            .transform = at(Vec3{}, mark_lift),
            .visual = PartVisual::of_rect(
                Kind::Strip, rect(math::Vec2{width, length}, telegraph.opacity * box_flash_opacity_factor * *flash))}};
    }
    const float rim = telegraph.rim;
    const float solid = telegraph.opacity * rim_opacity_factor;
    const float grown = length * math::clamp(progress, 0.0F, 1.0F);
    const Vec3 along{0.0F, 0.0F, 1.0F};
    const Vec3 across{1.0F, 0.0F, 0.0F};
    std::vector<MarkPart> parts{
        MarkPart{.name = "mark_0_area",
                 .transform = at(Vec3{}, mark_lift),
                 .visual = PartVisual::of_rect(Kind::Area, rect(math::Vec2{width, length}, telegraph.opacity))},
        MarkPart{.name = "mark_0_rim_near",
                 .transform = at(along * (-(length - rim) / 2.0F), mark_lift + 0.005F),
                 .visual = PartVisual::of_rect(Kind::Strip, rect(math::Vec2{width, rim}, solid))},
        MarkPart{.name = "mark_0_rim_far",
                 .transform = at(along * ((length - rim) / 2.0F), mark_lift + 0.005F),
                 .visual = PartVisual::of_rect(Kind::Strip, rect(math::Vec2{width, rim}, solid))},
        MarkPart{.name = "mark_0_rim_left",
                 .transform = at(across * ((width - rim) / 2.0F), mark_lift + 0.005F),
                 .visual = PartVisual::of_rect(Kind::Strip, rect(math::Vec2{rim, length}, solid))},
        MarkPart{.name = "mark_0_rim_right",
                 .transform = at(across * (-(width - rim) / 2.0F), mark_lift + 0.005F),
                 .visual = PartVisual::of_rect(Kind::Strip, rect(math::Vec2{rim, length}, solid))},
    };
    if (grown > 0.01F) {
        // From the near edge (the monster's side) out towards the far edge as the hit nears.
        parts.push_back(
            {.name = "mark_0_growing",
             .transform = at(along * ((grown - length) / 2.0F), mark_lift + 0.0025F),
             .visual = PartVisual::of_rect(
                 Kind::Strip, rect(math::Vec2{width, grown}, telegraph.opacity * box_growing_opacity_factor))});
    }
    return parts;
}

std::vector<MarkPart> mark_parts(const MonsterSpecial& special, Vec3 feet, const std::vector<Vec3>& spots,
                                 float seconds) {
    switch (special.area.kind) {
        case MonsterSpecialArea::Kind::Box:
            return spots.empty() ? std::vector<MarkPart>{} : box_parts_of(special, feet, spots.front(), seconds);
        case MonsterSpecialArea::Kind::Shockwave:
            return spots.empty() ? std::vector<MarkPart>{} : shockwave_parts(special, spots.front(), seconds);
        case MonsterSpecialArea::Kind::Circles:
            break;
    }
    std::vector<MarkPart> parts;
    for (std::size_t index = 0; index < spots.size(); ++index) {
        add_circle_spot(parts, special, index, spots[index], seconds);
    }
    return parts;
}

std::optional<MarkParts> shown_special(const MarkParts* kept, const Monster& monster, const MonsterSpecial& special,
                                       const MonsterMark* marks, Vec3 feet, std::optional<float> clock,
                                       float frame_seconds) {
    const std::pair<std::uint32_t, std::uint32_t> use_now{monster.special, monster.specials};
    const bool running = monster.mode == Mode::Special || monster.mode == Mode::SpecialRecover;
    // Which use of the special: the count reached at its hit names the same use as before it.
    const bool same_use = kept != nullptr && kept->special.first == use_now.first &&
                          (kept->special.second == use_now.second || kept->special.second + 1 == use_now.second);
    float seconds = 0.0F;
    if (clock) {
        seconds = *clock;
    } else if (same_use) {
        seconds = kept->seconds + frame_seconds;
    }
    const std::pair<std::uint32_t, std::uint32_t> use_id = same_use ? kept->special : use_now;
    const bool clocked = clock.has_value() || (same_use && kept->clocked);
    if (marks != nullptr && running) {
        MarkParts now;
        now.spots = spots_in_order(special, feet, marks->spots);
        now.feet = feet;
        now.special = use_id;
        now.seconds = seconds;
        now.clocked = clocked;
        return now;
    }
    if (!same_use || !clocked) {
        return std::nullopt;
    }
    if (seconds >= special_drawn_until(special, kept->spots.size())) {
        return std::nullopt;
    }
    MarkParts now;
    now.spots = kept->spots;
    now.feet = kept->feet;
    now.special = kept->special;
    now.seconds = seconds;
    now.clocked = clocked;
    return now;
}

}  // namespace retreat::modules_monsters
