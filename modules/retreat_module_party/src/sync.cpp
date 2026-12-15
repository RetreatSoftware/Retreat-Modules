// Every tick where the game is decided: the party book follows who plays, bodies carry their `PartyMember`, each
// player's `PartyView` and the members' minimap marks follow the book. Every frame on this machine: the panel and the
// HUD line.
#include <algorithm>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "internal.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/net_interest.hpp"
#include "retreat_engine_api/net_pose.hpp"
#include "retreat_engine_api/net_state.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/time.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_api/ui_grid.hpp"
#include "retreat_engine_api/ui_hud.hpp"
#include "retreat_engine_api/ui_panel.hpp"
#include "retreat_gameplay_api/expedition.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/social.hpp"

namespace retreat::modules_party {

namespace api = engine_api;
using api::Entity;
using api::World;
using gameplay_api::CharacterId;
using gameplay_api::PlayerId;

std::string party_view_name(const CharacterId& character) {
    return "party_view_" + character.value;
}

std::string party_mark_name(const CharacterId& viewer, const CharacterId& member) {
    return "party_mark_" + viewer.value + "_" + member.value;
}

std::string party_line(const PartyView& view) {
    std::string line;
    const auto add = [&line](const std::string& part) {
        if (!line.empty()) {
            line += "  |  ";
        }
        line += part;
    };
    if (!view.members.empty()) {
        std::string names = "Party: " + view.members.front() + " (leader)";
        for (std::size_t i = 1; i < view.members.size(); ++i) {
            names += ", " + view.members[i];
        }
        add(names);
    }
    if (!view.invited_by.empty()) {
        add(view.invited_by + " invites you to a party");
    }
    if (!view.notice.empty()) {
        add(view.notice);
    }
    return line;
}

namespace detail {
namespace {

// One playing body.
struct Playing {
    Entity body{};
    PlayerId player;
    CharacterId character;
    std::string name;
    gameplay_api::Vec3 feet{};
};

[[nodiscard]] bool is_live(World& world, Entity entity) {
    return !world.has<api::RetiredEntity>(entity) && !world.has<api::RemoveNetEntity>(entity);
}

// Every playing body, by character id.
[[nodiscard]] std::vector<Playing> playing_bodies(World& world) {
    const gameplay_api::CharacterSize size = world.resource<gameplay_api::CharacterSize>();
    std::vector<Playing> found;
    for (const Entity body : world.holders_of<gameplay_api::PlayingCharacter>()) {
        if (world.has<api::RetiredEntity>(body) || world.has<api::RemovePhysicsBody>(body) ||
            !world.has<PlayerId>(body) || !world.has<api::Transform>(body)) {
            continue;
        }
        const auto& playing = world.get<gameplay_api::PlayingCharacter>(body);
        found.push_back(Playing{.body = body,
                                .player = world.get<PlayerId>(body),
                                .character = playing.id,
                                .name = playing.name,
                                .feet = size.feet(world.get<api::Transform>(body).translation)});
    }
    std::ranges::stable_sort(found, {}, [](const Playing& p) -> const std::string& { return p.character.value; });
    return found;
}

void set_party(World& world, Entity body, std::optional<std::uint32_t> party) {
    const bool has = world.has<gameplay_api::PartyMember>(body);
    if (!party) {
        if (has) {
            world.remove<gameplay_api::PartyMember>(body);
        }
    } else if (!has || world.get<gameplay_api::PartyMember>(body).party != *party) {
        world.add<gameplay_api::PartyMember>(body, gameplay_api::PartyMember{.party = *party});
    }
}

void set_private(World& world, Entity entity, PlayerId player) {
    if (!world.has<api::NetPrivateTo>(entity) || world.get<api::NetPrivateTo>(entity).client_id != player.value) {
        world.add<api::NetPrivateTo>(entity, api::NetPrivateTo{.client_id = player.value});
    }
}

[[nodiscard]] Entity spawn_with_name(World& world, const std::string& name) {
    const Entity entity = world.spawn();
    if (const auto named = world.set_name(entity, name); !named) {
        throw api::FatalError("party: cannot name an entity `" + name + "`: " + named.error().message);
    }
    return entity;
}

// Every playing character's view, private to its player; views of characters that stopped go.
void keep_views(World& world, const std::vector<Playing>& playing, const PartyBook& book) {
    std::map<std::string, std::string> names;
    for (const Playing& p : playing) {
        names.emplace(p.character.value, p.name);
    }
    const auto name_of = [&names](const CharacterId& id) {
        const auto found = names.find(id.value);
        return found != names.end() ? found->second : id.value;
    };
    for (const Entity entity : world.holders_of<PartyView>()) {
        const CharacterId character = world.get<PartyView>(entity).character;
        if (is_live(world, entity) &&
            std::ranges::none_of(playing, [&](const Playing& p) { return p.character == character; })) {
            world.add<api::RemoveNetEntity>(entity);
        }
    }
    for (const Playing& p : playing) {
        std::vector<std::string> members;
        if (const Party* party = book.party_of(p.character); party != nullptr) {
            members.push_back(name_of(party->leader));
            for (const CharacterId& member : party->members) {
                if (member != party->leader) {
                    members.push_back(name_of(member));
                }
            }
        }
        const Invite* invite = book.invite_for(p.character);
        const std::string invited_by = invite != nullptr ? name_of(invite->inviter) : std::string{};
        const std::string name = party_view_name(p.character);
        auto entity = gameplay_api::named_entity(world, name);
        if (!entity) {
            entity = spawn_with_name(world, name);
            world.add<PartyView>(*entity, PartyView{.character = p.character,
                                                    .members = members,
                                                    .invited_by = invited_by,
                                                    .notice = {},
                                                    .notice_serial = 0});
        } else {
            auto& view = world.get<PartyView>(*entity);
            if (view.members != members || view.invited_by != invited_by) {
                view.members = members;
                view.invited_by = invited_by;
            }
        }
        set_private(world, *entity, p.player);
    }
}

struct WantedMark {
    std::string name;
    PlayerId viewer;
    CharacterId member;
    gameplay_api::Vec3 feet{};
};

// The members' marks: one per (viewer, other member) pair, following the member.
void keep_marks(World& world, const std::vector<Playing>& playing, const PartyBook& book) {
    std::vector<WantedMark> wanted;
    for (const Party& party : book.parties()) {
        const auto in_party = [&party](const Playing& p) {
            return std::ranges::find(party.members, p.character) != party.members.end();
        };
        for (const Playing& viewer : playing) {
            for (const Playing& member : playing) {
                if (in_party(viewer) && in_party(member) && viewer.character != member.character) {
                    wanted.push_back(WantedMark{.name = party_mark_name(viewer.character, member.character),
                                                .viewer = viewer.player,
                                                .member = member.character,
                                                .feet = member.feet});
                }
            }
        }
    }
    for (const Entity entity : world.holders_of<PartyMark>()) {
        const std::string name(world.name_of(entity).value_or(""));
        if (is_live(world, entity) &&
            std::ranges::none_of(wanted, [&](const WantedMark& w) { return w.name == name; })) {
            world.add<api::RemoveNetEntity>(entity);
        }
    }
    for (const WantedMark& mark : wanted) {
        auto entity = gameplay_api::named_entity(world, mark.name);
        if (!entity) {
            entity = spawn_with_name(world, mark.name);
            world.add<api::NetPose>(*entity, api::NetPose{.translation = mark.feet});
            world.add<api::Transform>(*entity, api::Transform{.translation = mark.feet});
            world.add<api::NetZoneWide>(*entity);
            world.add<gameplay_api::MapMarker>(*entity,
                                               gameplay_api::MapMarker{.kind = gameplay_api::MarkerKind::PartyMember});
            world.add<PartyMark>(*entity, PartyMark{.member = mark.member});
        } else if (auto& pose = world.get<api::NetPose>(*entity); pose.translation != mark.feet) {
            pose.translation = mark.feet;
        }
        set_private(world, *entity, mark.viewer);
    }
}

void check(const std::expected<void, std::string>& result) {
    if (!result) {
        throw api::FatalError("party: " + result.error());
    }
}

void show_entry(api::UiPanels& panels, const char* entry, bool shown) {
    const auto entries = panels.visible_entries(panel);
    const bool is_shown = std::ranges::any_of(entries, [&](const api::UiButtonEntry& e) { return e.id == entry; });
    if (is_shown != shown) {
        check(shown ? panels.show_entry(panel, entry) : panels.hide_entry(panel, entry));
    }
}

}  // namespace

void keep_parties(World& world) {
    if (!gameplay_api::is_authority(world)) {
        return;
    }
    const std::vector<Playing> playing = playing_bodies(world);
    std::vector<CharacterId> ids;
    ids.reserve(playing.size());
    for (const Playing& p : playing) {
        ids.push_back(p.character);
    }
    auto& book = world.resource<PartyBook>();
    book.keep_only(ids);
    book.tick();
    const PartyBook snapshot = book;
    for (const Playing& p : playing) {
        const Party* party = snapshot.party_of(p.character);
        set_party(world, p.body, party != nullptr ? std::optional(party->id) : std::nullopt);
    }
    keep_views(world, playing, snapshot);
    keep_marks(world, playing, snapshot);
}

void show_party(World& world) {
    const float now = static_cast<float>(world.resource<api::RealTime>().elapsed_ns()) / 1.0e9F;
    const float seconds = world.resource<PartyConfig>().notice_seconds;
    std::optional<PartyView> view = own_view(world);
    if (view) {
        NoticeShown& shown = world.resource<NoticeShown>();
        if (shown.serial != view->notice_serial) {
            shown = NoticeShown{.serial = view->notice_serial, .since = now};
        }
        if (now - shown.since >= seconds) {
            view->notice.clear();
        }
    }
    // The panel and the line step aside while item windows are open (they reach the bottom of the view); an invitation
    // waits for them to close.
    const api::UiGrids* grids = world.try_resource<api::UiGrids>();
    const bool windows_open = grids != nullptr && !grids->empty();
    const bool invited = view && !view->invited_by.empty();
    const bool visible = !windows_open && view && (world.resource<PanelWanted>().wanted || invited);
    auto& panels = world.resource<api::UiPanels>();
    if (panels.is_visible(panel) != visible) {
        check(panels.set_visible(panel, visible));
    }
    // Only the buttons that do something now: answer an invitation, leave a party.
    show_entry(panels, "accept", invited);
    show_entry(panels, "decline", invited);
    show_entry(panels, "leave", view && !view->members.empty());
    const std::string line = view && !windows_open ? party_line(*view) : std::string{};
    auto& hud = world.resource<api::UiHud>();
    const api::HudState* state = hud.widget(party_widget);
    if (state == nullptr || state->text != line) {
        check(hud.set_text(party_widget, line));
        check(hud.set_style(party_widget, api::HudStyle{.color = api::SrgbColor(1.0F, 0.85F, 0.2F),
                                                        .panel = api::SrgbColor(0.0F, 0.0F, 0.0F, 0.55F)}));
    }
    const bool shown = !line.empty();
    state = hud.widget(party_widget);
    if (state != nullptr && state->visible != shown) {
        check(hud.set_visible(party_widget, shown));
    }
}

}  // namespace detail
}  // namespace retreat::modules_party
