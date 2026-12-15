// A monster kind's own sounds (Rust `sounds.rs`).
#include "retreat_module_monsters/sounds.hpp"

#include <algorithm>
#include <format>

#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_engine_api/time.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/time.hpp"
#include "retreat_module_monsters/config.hpp"
#include "retreat_module_monsters/fighting.hpp"
#include "systems.hpp"

namespace retreat::modules_monsters {

namespace {

// A number from `name` and `count`, the same on every machine and platform (FNV-1a).
std::uint32_t mix(const std::string& name, std::uint32_t count) {
    std::uint32_t hash = 0x811c9dc5U;
    for (const char byte : name) {
        hash ^= static_cast<std::uint8_t>(byte);
        hash *= 0x01000193U;
    }
    for (std::uint32_t shift = 0; shift < 32; shift += 8) {
        hash ^= (count >> shift) & 0xFFU;
        hash *= 0x01000193U;
    }
    return hash;
}

}  // namespace

const char* MonsterSound::what() const {
    switch (kind) {
        case Kind::BiteWindup:
            return "monster_bite_windup";
        case Kind::Bite:
            return "monster_bite";
        case Kind::Hurt:
            return "monster_hurt";
        case Kind::Chitter:
            return "monster_idle";
        case Kind::SpecialStart:
            return "monster_special_start";
        case Kind::SpecialHit:
            return "monster_special_hit";
        case Kind::SpecialCue:
            return "monster_special_cue";
        case Kind::Notice:
            return "monster_notice";
        case Kind::Death:
            return "monster_death";
    }
    return "monster_death";
}

std::uint32_t MonsterSound::count() const {
    return kind == Kind::Death ? 1 : number;
}

MonsterSoundsDue monster_sounds(const std::optional<MonsterSoundMemory>& heard, const Monster& monster, bool alive,
                                std::optional<std::uint32_t> special_cue_ticks) {
    using Kind = MonsterSound::Kind;
    const bool winding_up = alive && monster.mode == Mode::Windup;
    const bool in_special = alive && monster.mode == Mode::Special;
    const std::uint32_t special_of = in_special ? monster.specials + 1 : monster.specials;
    std::uint32_t special_ticks = 0;
    if (heard.has_value() && in_special && heard->special_of == special_of) {
        special_ticks = heard->special_ticks + 1;
    }
    const bool fighting = alive && is_fighting(monster.mode);
    MonsterSoundMemory now;
    now.alive = alive;
    now.fighting = fighting;
    now.notices = heard.has_value() ? heard->notices : 0;
    now.special_ticks = special_ticks;
    // The first sight is silent: a cue of a special seen mid-way counts as heard.
    now.special_cue_of = heard.has_value() ? 0 : special_of;
    now.specials = monster.specials;
    now.special_of = special_of;
    now.swings = monster.swings;
    now.hurts = monster.hurts;
    now.chitters = monster.chitters;
    now.windup_of = winding_up ? monster.swings + 1 : monster.swings;
    if (!heard.has_value()) {
        return {.sounds = {}, .memory = now};
    }
    const MonsterSoundMemory& before = *heard;
    std::uint32_t special_cue_of = before.special_cue_of;
    std::vector<MonsterSound> sounds;
    std::uint32_t notices = before.notices;
    if (fighting && !before.fighting) {
        notices += 1;
        sounds.push_back({.kind = Kind::Notice, .number = notices});
    }
    if (before.alive && !alive) {
        sounds.push_back({.kind = Kind::Death, .number = 0});
    }
    if (winding_up && now.windup_of > before.windup_of) {
        sounds.push_back({.kind = Kind::BiteWindup, .number = now.windup_of});
    }
    if (now.swings > before.swings) {
        sounds.push_back({.kind = Kind::Bite, .number = now.swings});
    }
    if (now.hurts > before.hurts) {
        sounds.push_back({.kind = Kind::Hurt, .number = now.hurts});
    }
    if (now.chitters > before.chitters) {
        sounds.push_back({.kind = Kind::Chitter, .number = now.chitters});
    }
    if (in_special && now.special_of > before.special_of) {
        sounds.push_back({.kind = Kind::SpecialStart, .number = now.special_of});
    }
    if (now.specials > before.specials) {
        sounds.push_back({.kind = Kind::SpecialHit, .number = now.specials});
    }
    if (in_special && special_cue_ticks.has_value() && special_ticks >= *special_cue_ticks &&
        special_cue_of < special_of) {
        sounds.push_back({.kind = Kind::SpecialCue, .number = special_of});
        special_cue_of = special_of;
    }
    // A rewound count is not heard again: keep the highest seen.
    MonsterSoundMemory memory;
    memory.swings = std::max(now.swings, before.swings);
    memory.hurts = std::max(now.hurts, before.hurts);
    memory.chitters = std::max(now.chitters, before.chitters);
    memory.windup_of = std::max(now.windup_of, before.windup_of);
    memory.specials = std::max(now.specials, before.specials);
    memory.special_of = std::max(now.special_of, before.special_of);
    memory.special_ticks = special_ticks;
    memory.special_cue_of = special_cue_of;
    memory.alive = alive;
    memory.fighting = fighting;
    memory.notices = notices;
    return {.sounds = std::move(sounds), .memory = memory};
}

std::uint32_t chitter_gap_ticks(std::uint32_t every_ticks, const std::string& name, std::uint32_t chitters) {
    const std::uint32_t spread = every_ticks / 2;
    const std::uint32_t low = every_ticks - spread / 2;
    return std::max<std::uint32_t>(low + mix(name, chitters) % (spread + 1), 1);
}

std::size_t chitter_variant(std::size_t variants, const std::string& name, std::uint32_t chitters) {
    if (variants == 0) {
        return 0;
    }
    return static_cast<std::size_t>(mix(name, chitters + 0x9e37U)) % variants;
}

void count_chitters(engine_api::World& world) {
    if (!gameplay_api::is_authority(world)) {
        return;
    }
    const auto config = world.resource<const MonstersConfig>();
    const auto timestep = world.resource<const engine_api::FixedTime>().timestep_ns();
    struct Change {
        engine_api::Entity entity;
        ChitterClock clock;
        std::optional<std::uint32_t> chitters;
    };
    std::vector<Change> changes;
    world.for_each_named_in_name_order<const Monster, const gameplay_api::Health, const Brain>(
        [&](engine_api::Entity entity, const Monster& monster, const gameplay_api::Health& health, const Brain&) {
            if (world.has<engine_api::RetiredEntity>(entity)) {
                return;
            }
            const MonsterKind* kind = config.kind(monster.kind);
            if (kind == nullptr || kind->sounds.idle.empty() || !health.is_alive()) {
                return;
            }
            const auto* old = world.try_get<const ChitterClock>(entity);
            ChitterClock clock = old != nullptr ? *old : ChitterClock{};
            if (!chitters_while(monster.mode)) {
                clock.ticks = 0;
                changes.push_back({.entity = entity, .clock = clock, .chitters = std::nullopt});
                return;
            }
            clock.ticks += 1;
            const std::uint32_t every = gameplay_api::ticks_from_seconds(kind->sounds.idle_every_seconds, timestep);
            const std::string name(world.name_of(entity).value_or(""));
            if (clock.ticks >= chitter_gap_ticks(every, name, monster.chitters)) {
                clock.ticks = 0;
                changes.push_back({.entity = entity, .clock = clock, .chitters = monster.chitters + 1});
            } else {
                changes.push_back({.entity = entity, .clock = clock, .chitters = std::nullopt});
            }
        });
    for (const Change& change : changes) {
        world.add<ChitterClock>(change.entity, change.clock);
        if (change.chitters.has_value()) {
            if (auto* monster = world.try_get<Monster>(change.entity)) {
                monster->chitters = *change.chitters;
            }
        }
    }
}

void play_monster_sounds(engine_api::World& world) {
    if (world.resource<const engine_api::NetReplaying>().replaying) {
        return;
    }
    const auto& config = world.resource<const MonstersConfig>();
    const auto timestep = world.resource<const engine_api::FixedTime>().timestep_ns();
    // Monsters are drawn in the server's past on a client.
    const auto time = world.resource<const engine_api::NetLocalClient>().client_id.has_value()
                          ? engine_api::EffectTime::RemoteView
                          : engine_api::EffectTime::Present;
    auto& heard = world.resource<HeardMonsters>();
    std::map<std::string, MonsterSoundMemory> seen_now;
    world.for_each_named_in_name_order<const Monster, const engine_api::Transform>(
        [&](engine_api::Entity entity, const Monster& monster, const engine_api::Transform& transform) {
            if (world.has<engine_api::RetiredEntity>(entity)) {
                return;
            }
            const std::string name(world.name_of(entity).value_or(""));
            const auto* health = world.try_get<const gameplay_api::Health>(entity);
            const bool alive = health == nullptr || health->is_alive();
            const MonsterKind* kind = config.kind(monster.kind);
            if (kind == nullptr) {
                // Not remembered either way: the Rust map keeps the entry of a kind it cannot find only until retain.
                if (const auto old = heard.memory.find(name); old != heard.memory.end()) {
                    seen_now.emplace(name, old->second);
                }
                return;
            }
            const MonsterSounds& cues = kind->sounds;
            // The running (or last) special's own cues: each special of a kind sounds its own.
            const MonsterSpecialSounds* special_cues =
                monster.special < cues.specials.size() ? &cues.specials[monster.special] : nullptr;
            std::optional<std::uint32_t> cue_ticks;
            if (special_cues != nullptr && special_cues->cue.has_value()) {
                cue_ticks = gameplay_api::ticks_from_seconds(special_cues->cue_seconds, timestep);
            }
            std::optional<MonsterSoundMemory> before;
            if (const auto old = heard.memory.find(name); old != heard.memory.end()) {
                before = old->second;
            }
            const MonsterSoundsDue due = monster_sounds(before, monster, alive, cue_ticks);
            seen_now.insert_or_assign(name, due.memory);
            for (const MonsterSound& sound : due.sounds) {
                const std::optional<SoundCue>* cue = nullptr;
                std::optional<SoundCue> chosen;
                switch (sound.kind) {
                    case MonsterSound::Kind::BiteWindup:
                        cue = &cues.bite_windup;
                        break;
                    case MonsterSound::Kind::Bite:
                        cue = &cues.bite;
                        break;
                    case MonsterSound::Kind::Hurt:
                        cue = &cues.hurt;
                        break;
                    case MonsterSound::Kind::Notice:
                        cue = &cues.notice;
                        break;
                    case MonsterSound::Kind::Death:
                        cue = &cues.death;
                        break;
                    case MonsterSound::Kind::SpecialStart:
                        cue = special_cues != nullptr ? &special_cues->start : nullptr;
                        break;
                    case MonsterSound::Kind::SpecialHit:
                        cue = special_cues != nullptr ? &special_cues->hit : nullptr;
                        break;
                    case MonsterSound::Kind::SpecialCue:
                        cue = special_cues != nullptr ? &special_cues->cue : nullptr;
                        break;
                    case MonsterSound::Kind::Chitter:
                        if (!cues.idle.empty()) {
                            chosen = cues.idle[chitter_variant(cues.idle.size(), name, sound.number)];
                            cue = &chosen;
                        }
                        break;
                }
                if (cue == nullptr || !cue->has_value()) {
                    continue;
                }
                engine_api::SoundEvent event = (*cue)->event(std::format("{}/{}/{}", sound.what(), name, sound.count()),
                                                             transform.translation, time);
                if (sound.kind == MonsterSound::Kind::Chitter) {
                    event.at = engine_api::SoundPosition{.position = transform.translation, .reach = cues.idle_reach};
                }
                world.resource<engine_api::SoundEvents>().play(std::move(event));
            }
        });
    // Forget monsters this machine no longer has.
    heard.memory = std::move(seen_now);
}

}  // namespace retreat::modules_monsters
