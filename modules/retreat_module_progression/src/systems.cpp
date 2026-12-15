// Loading, experience, stats and saving, where the game is decided (port of systems.rs).
#include "systems.hpp"

#include <algorithm>
#include <cstdint>
#include <iostream>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_store/record_store.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/grid_item.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/progression.hpp"
#include "retreat_gameplay_api/stats.hpp"
#include "retreat_module_progression/config.hpp"
#include "retreat_module_progression/module.hpp"
#include "retreat_module_progression/xp.hpp"

namespace retreat::modules_progression {

namespace {

using engine_api::Entity;
using gameplay_api::CharacterProgress;
using gameplay_api::PlayingCharacter;

[[nodiscard]] engine_store::RecordKey record_key(const PlayingCharacter& character) {
    return engine_store::RecordKey{.owner = gameplay_api::character_record_owner(character.id),
                                   .part = std::string(progress_record_part)};
}

// The progress last saved or loaded for each playing character on this machine (the server's). C++ has no change
// detection, so a body's progress is written when it differs from this, or when there is none yet (a new body's
// progress counted as changed in Rust).
// NOLINTNEXTLINE(bugprone-exception-escape): the implicit move of std::map may allocate
struct SavedProgress {
    std::map<std::string, CharacterProgress> by_character;
};

[[nodiscard]] bool is_retired(engine_api::World& world, Entity entity) {
    return world.has<engine_api::RetiredEntity>(entity);
}

// The saved progress of a character (level 1 when there is none or it cannot be read).
[[nodiscard]] CharacterProgress saved_progress(engine_api::World& world, const PlayingCharacter& character) {
    const CharacterProgress fresh{.level = 1};
    const engine_store::RecordStore* store = world.try_resource<engine_store::RecordStore>();
    if (store == nullptr) {
        return fresh;
    }
    const engine_store::RecordKey key = record_key(character);
    const auto record = store->read(key);
    if (!record) {
        std::cerr << "progression: " << record.error().message << "; " << character.id.value << " starts at level 1\n";
        return fresh;
    }
    if (!*record) {
        return fresh;
    }
    if (const auto checked = (*record)->check_not_newer_than(key, progress_record_version); !checked) {
        std::cerr << "progression: " << checked.error().message << "\n";
        return fresh;
    }
    const engine_store::Json& data = (*record)->data;
    const auto number = [&data](const char* field) -> std::uint32_t {
        return data.is_object() && data.contains(field) && data.at(field).is_number_unsigned()
                   ? static_cast<std::uint32_t>(data.at(field).get<std::uint64_t>())
                   : 0U;
    };
    CharacterProgress progress{.level = std::max(number("level"), 1U), .xp = number("xp"), .xp_to_next = 0};
    if (data.is_object() && data.contains("class") && data.at("class").is_string()) {
        progress.class_id = data.at("class").get<std::string>();
    }
    return progress;
}

}  // namespace

// Gives every playing body its saved progress (authoritative machine).
void attach_progress(engine_api::World& world) {
    if (!gameplay_api::is_authority(world)) {
        return;
    }
    std::vector<std::pair<Entity, PlayingCharacter>> fresh;
    world.for_each_named_in_name_order<const PlayingCharacter, const gameplay_api::PlayerId>(
        [&](Entity body, const PlayingCharacter& character, const gameplay_api::PlayerId&) {
            if (!world.has<CharacterProgress>(body) && !is_retired(world, body) &&
                !world.has<engine_api::RemovePhysicsBody>(body)) {
                fresh.emplace_back(body, character);
            }
        });
    const ProgressionConfig config = world.resource<ProgressionConfig>();
    for (const auto& [body, character] : fresh) {
        CharacterProgress progress = saved_progress(world, character);
        // Brings xp_to_next up to date (and a level the curve already passed).
        static_cast<void>(gain_xp(progress, 0, config.curve, config.max_level));
        world.add<CharacterProgress>(body, progress);
    }
}

// Adds the tick's experience (authoritative machine).
void award_xp(engine_api::World& world) {
    const ProgressionConfig config = world.resource<ProgressionConfig>();
    for (const gameplay_api::XpAwarded& award : gameplay_api::read_messages<gameplay_api::XpAwarded>(world)) {
        auto* progress = world.try_get<CharacterProgress>(award.body);
        if (progress == nullptr || is_retired(world, award.body)) {
            continue;
        }
        CharacterProgress next = *progress;
        static_cast<void>(gain_xp(next, award.amount, config.curve, config.max_level));
        if (!(next == *progress)) {
            *progress = next;
        }
    }
}

// Stats, level and known abilities of every body with progress (authoritative machine: only it sees everyone's
// equipment).
void derive_all(engine_api::World& world) {
    if (!gameplay_api::is_authority(world)) {
        return;
    }
    struct Derived {
        Entity body;
        CharacterProgress progress;
        PlayingCharacter character;
        gameplay_api::Stats buffs;
    };
    std::vector<Derived> bodies;
    world.for_each_named_in_name_order<const CharacterProgress, const PlayingCharacter>(
        [&](Entity body, const CharacterProgress& progress, const PlayingCharacter& character) {
            if (is_retired(world, body)) {
                return;
            }
            const auto* buffs = world.try_get<const gameplay_api::ActiveBuffs>(body);
            bodies.push_back(Derived{.body = body,
                                     .progress = progress,
                                     .character = character,
                                     .buffs = buffs != nullptr ? buffs->stats() : gameplay_api::Stats{}});
        });
    const gameplay_api::StatRules rules = world.resource<ProgressionConfig>().stat_rules;
    const gameplay_api::ClassCatalog classes = world.resource<gameplay_api::ClassCatalog>();
    for (const Derived& each : bodies) {
        const std::vector<gameplay_api::GridItem> worn = gameplay_api::equipped_items(world, each.character.id);
        const gameplay_api::Stats gear = gameplay_api::gear_stats(worn);
        const gameplay_api::ClassDef* class_def =
            each.progress.class_id ? classes.class_of(*each.progress.class_id) : nullptr;
        const gameplay_api::Stats class_gains = class_def != nullptr ? class_def->per_level : gameplay_api::Stats{};
        const gameplay_api::CharacterStats stats =
            gameplay_api::derive_stats(rules, each.progress.level, class_gains, gear, each.buffs);
        const gameplay_api::KnownAbilities known{
            .abilities = class_def != nullptr ? gameplay_api::unlocked_abilities(*class_def, each.progress.level)
                                              : std::vector<std::string>{}};
        const gameplay_api::CharacterLevel level{.value = each.progress.level};
        const auto* current_stats = world.try_get<const gameplay_api::CharacterStats>(each.body);
        if (current_stats == nullptr || !(*current_stats == stats)) {
            world.add<gameplay_api::CharacterStats>(each.body, stats);
        }
        const auto* current_known = world.try_get<const gameplay_api::KnownAbilities>(each.body);
        if (current_known == nullptr || !(*current_known == known)) {
            world.add<gameplay_api::KnownAbilities>(each.body, known);
        }
        const auto* current_level = world.try_get<const gameplay_api::CharacterLevel>(each.body);
        if (current_level == nullptr || !(*current_level == level)) {
            world.add<gameplay_api::CharacterLevel>(each.body, level);
        }
    }
}

// Saves the progress of every body whose progress changed (authoritative machine with records).
void save_changed(engine_api::World& world) {
    // A client has no records; `accepting` is the contract's "this machine does not decide".
    auto* store = world.try_resource<engine_store::RecordStore>();
    if (world.resource<engine_api::NetInputQueue>().accepting || store == nullptr) {
        return;
    }
    auto& saved = world.init_resource<SavedProgress>().by_character;
    std::map<std::string, CharacterProgress> next;
    world.for_each_named_in_name_order<const CharacterProgress, const PlayingCharacter>(
        [&](Entity body, const CharacterProgress& progress, const PlayingCharacter& character) {
            if (is_retired(world, body)) {
                return;
            }
            next[character.id.value] = progress;
            const auto known = saved.find(character.id.value);
            if (known != saved.end() && known->second == progress) {
                return;
            }
            engine_store::Json data = engine_store::Json::object();
            data["level"] = progress.level;
            data["xp"] = progress.xp;
            data["class"] = progress.class_id ? engine_store::Json(*progress.class_id) : engine_store::Json(nullptr);
            if (const auto put = store->put(record_key(character), progress_record_version, std::move(data)); !put) {
                std::cerr << "progression: the progress of " << character.id.value
                          << " cannot be saved: " << put.error().message << "\n";
            }
        });
    saved = std::move(next);
}

}  // namespace retreat::modules_progression
