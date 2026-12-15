// The module preview of crawler_hud: the module with its default looks. Its scripts select `crawler_health` first (the
// demo character `player_0`), `vitals` and `progression` (whose state the bars show). `preview.protect <ticks>`,
// `preview.channel <ticks>` and `preview.announce <text...>` give the character what the middle and top lines show.
#include "retreat_preview/preview.hpp"

#include <string>

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/net_pose.hpp"
#include "retreat_gameplay_api/expedition.hpp"
#include "retreat_gameplay_api/interaction.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/progression.hpp"
#include "retreat_module_crawler_hud/module.hpp"

namespace retreat::preview {
namespace {

std::expected<engine_api::Entity, engine_api::CommandError> character(engine_api::World& world,
                                                                      const engine_api::CommandArgs& args) {
    const auto entity = world.find_by_name(gameplay_api::player_entity_name({.value = 0}));
    if (!entity) {
        return std::unexpected(args.failure("the preview character does not exist yet"));
    }
    return *entity;
}

engine_api::CommandResult protect_command(engine_api::World& world, const engine_api::CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto ticks = args.parse<std::uint32_t>(0, "ticks");
    const auto body = character(world, args);
    if (!ticks || !body) {
        return std::unexpected(!ticks ? ticks.error() : body.error());
    }
    world.add<gameplay_api::Protection>(*body, gameplay_api::Protection{.ticks_left = *ticks});
    return engine_api::CommandOutcome::proceed();
}

engine_api::CommandResult channel_command(engine_api::World& world, const engine_api::CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto ticks = args.parse<std::uint32_t>(0, "ticks");
    const auto body = character(world, args);
    if (!ticks || !body) {
        return std::unexpected(!ticks ? ticks.error() : body.error());
    }
    auto channel = gameplay_api::Channel::start(gameplay_api::ChannelAction::Extract, *ticks * 2, {});
    channel.ticks_left = *ticks;
    world.add<gameplay_api::Channel>(*body, channel);
    return engine_api::CommandOutcome::proceed();
}

engine_api::CommandResult announce_command(engine_api::World& world, const engine_api::CommandArgs& args) {
    const auto words = args.rest(0);
    if (words.empty()) {
        return std::unexpected(args.failure("usage: preview.announce <text...>"));
    }
    std::string text;
    for (const auto& word : words) {
        text += (text.empty() ? "" : " ") + std::string(word);
    }
    const auto entity = world.spawn_named("preview_announcement");
    if (!entity) {
        return std::unexpected(args.failure("there is already an announcement"));
    }
    world.add<gameplay_api::Announcement>(*entity, gameplay_api::Announcement::create(text, 6400));
    world.add<engine_api::NetPose>(*entity);
    return engine_api::CommandOutcome::proceed();
}

}  // namespace

void preview_crawler_hud(engine_api::App& app) {
    modules_crawler_hud::install_crawler_hud(app);
    engine_api::register_command(app, "preview.protect", "preview.protect <ticks>", &protect_command);
    engine_api::register_command(app, "preview.channel", "preview.channel <ticks>", &channel_command);
    engine_api::register_command(app, "preview.announce", "preview.announce <text...>", &announce_command);
}

}  // namespace retreat::preview
