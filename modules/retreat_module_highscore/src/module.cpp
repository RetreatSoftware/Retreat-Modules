#include "retreat_module_highscore/module.hpp"

#include <algorithm>
#include <iostream>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_store/save_store.hpp"

namespace retreat::modules_highscore {

namespace {

using engine_api::CommandArgs;
using engine_api::CommandResult;
using engine_api::World;

[[nodiscard]] std::expected<std::uint64_t, std::string> number(std::uint32_t version, const engine_store::Json& data,
                                                               const char* field) {
    const auto found = data.find(field);
    if (found == data.end() || !found->is_number_unsigned()) {
        return std::unexpected("version " + std::to_string(version) + " data has no whole number `" + field +
                               "`: " + engine_store::write_json_text(data));
    }
    return found->get<std::uint64_t>();
}

CommandResult add_command(World& world, const CommandArgs& args) {
    if (const auto expected = args.expect_count(1); !expected) {
        return std::unexpected(expected.error());
    }
    const auto points = args.parse<std::uint32_t>(0, "points");
    if (!points) {
        return std::unexpected(points.error());
    }
    if (*points > max_points_per_add) {
        return std::unexpected(args.failure("<points> must be from 0 to " + std::to_string(max_points_per_add) +
                                            ", got " + std::to_string(*points)));
    }
    auto& score = world.resource<Score>();
    score.current += *points;
    score.best = std::max(score.best, score.current);
    return engine_api::CommandOutcome::proceed();
}

CommandResult reset_command(World& world, const CommandArgs& args) {
    if (const auto expected = args.expect_count(0); !expected) {
        return std::unexpected(expected.error());
    }
    world.resource<Score>().current = 0;
    return engine_api::CommandOutcome::proceed();
}

CommandResult save_command(World& world, const CommandArgs& args) {
    if (const auto expected = args.expect_count(0); !expected) {
        return std::unexpected(expected.error());
    }
    const engine_store::Json data = score_to_data(world.resource<Score>());
    if (const auto saved = world.resource<engine_store::SaveStore>().save(highscore_module_id, data_version, data);
        !saved) {
        return std::unexpected(args.failure(saved.error().message));
    }
    return engine_api::CommandOutcome::proceed();
}

CommandResult load_command(World& world, const CommandArgs& args) {
    if (const auto expected = args.expect_count(0); !expected) {
        return std::unexpected(expected.error());
    }
    const auto loaded = world.resource<engine_store::SaveStore>().load(highscore_module_id);
    if (!loaded) {
        return std::unexpected(args.failure(loaded.error().message));
    }
    if (!loaded->has_value()) {
        std::cerr << "highscore: no save yet, keeping the current score\n";
        return engine_api::CommandOutcome::proceed();
    }
    const engine_store::SavedData& saved = **loaded;
    if (const auto readable = saved.check_not_newer_than(highscore_module_id, data_version); !readable) {
        return std::unexpected(args.failure(readable.error().message));
    }
    const auto score = migrate(saved.version, saved.data);
    if (!score) {
        return std::unexpected(args.failure("the saved highscore cannot be read: " + score.error() +
                                            "; `save.delete highscore` removes it"));
    }
    world.resource<Score>() = *score;
    return engine_api::CommandOutcome::proceed();
}

CommandResult show_command(World& world, const CommandArgs& args) {
    if (const auto expected = args.expect_count(0); !expected) {
        return std::unexpected(expected.error());
    }
    const auto& score = world.resource<Score>();
    std::cerr << "highscore: score " << score.current << ", best " << score.best << '\n';
    return engine_api::CommandOutcome::proceed();
}

}  // namespace

engine_store::Json score_to_data(const Score& score) {
    engine_store::Json data = engine_store::Json::object();
    data["score"] = score.current;
    data["best"] = score.best;
    return data;
}

std::expected<Score, std::string> migrate(std::uint32_t version, const engine_store::Json& data) {
    // Version 1: one number, called `points`; the best score did not exist yet.
    if (version == 1) {
        const auto points = number(version, data, "points");
        if (!points) {
            return std::unexpected(points.error());
        }
        return Score{.current = *points, .best = *points};
    }
    if (version == data_version) {
        const auto current = number(version, data, "score");
        if (!current) {
            return std::unexpected(current.error());
        }
        const auto best = number(version, data, "best");
        if (!best) {
            return std::unexpected(best.error());
        }
        return Score{.current = *current, .best = *best};
    }
    return std::unexpected("the highscore module has no data version " + std::to_string(version) + " (it knows 1 to " +
                           std::to_string(data_version) + ")");
}

void install_highscore(engine_api::App& app) {
    app.world().init_resource<Score>();
    engine_api::register_command(app, "score.add", "score.add <points>", &add_command);
    engine_api::register_command(app, "score.reset", "score.reset", &reset_command);
    engine_api::register_command(app, "score.save", "score.save", &save_command);
    engine_api::register_command(app, "score.load", "score.load", &load_command);
    engine_api::register_command(app, "score.show", "score.show", &show_command);
}

}  // namespace retreat::modules_highscore
