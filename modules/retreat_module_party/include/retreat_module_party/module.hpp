// Party (port of `crates/retreat_module_party`; crawler plan, phase 5): players group up. Members cannot hurt each
// other and see each other on the minimap (decided with the user).
//
// - **Invite** (`party.invite <name>`, the "Invite (name)" field of the "Party" panel): a player invites a playing
//   character of this world by name (any area). Only a party's **leader** invites; a character in no party may invite,
//   and the party is made when the invitation is accepted, with the inviter as leader. A newer invitation replaces an
//   older one; an invitation lasts `PartyConfig::invite_seconds`. At most `PartyConfig::max_members` members.
// - **Answer** (`party.accept`, `party.decline`): the invited player's "Party" panel opens by itself.
// - **Leave and kick** (`party.leave`; `party.kick <name>`, the "Remove (name)" field, leader only): a leader who
//   leaves hands the lead to the member who joined next; a party of one ends.
// - **Logout:** a character that stops playing leaves its party. A body lingering in a dungeon still plays.
// - **No harm between members:** every member's body carries the contract's `PartyMember` (shared).
// - **Minimap:** an entity `party_mark_<viewer>_<member>` with the contract's `MapMarker` (PartyMember) at the
//   member's feet, private to the viewer's player and sent whatever the distance in that area (`NetZoneWide`).
// - **What a player sees of its party:** `party_view_<character>` with `PartyView`, private to its player, shown as
//   one HUD line at the bottom right (`party_line`).
//
// Parties are not saved (they end when the server stops). Requests follow the crawler's routing rule; a refusal is the
// player's `PartyView::notice`, never an error, except without a playing character. Key G (action `party_toggle`) or
// `party.toggle` shows and hides the panel. Assertions (this machine's player): `assert.party_members
// <names...|nobody>`, `assert.party_invited <name|nobody>`, `assert.party_notice <text...>`.
#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <vector>

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/net_state.hpp"
#include "retreat_gameplay_api/account.hpp"

namespace retreat::modules_party {

// The HUD line of the party (bottom right, above the minimap).
inline constexpr const char* party_widget = "party_line";

// Placeholder numbers (insert before installing to change them).
struct PartyConfig {
    // The most members a party has (leader included).
    std::size_t max_members = 4;
    // How long an invitation waits for an answer.
    float invite_seconds = 60.0F;
    // How long a refusal stays in the HUD line.
    float notice_seconds = 5.0F;
};

// One party: its id, its leader and its members in the order they joined (the leader among them).
struct Party {
    std::uint32_t id = 0;
    gameplay_api::CharacterId leader;
    std::vector<gameplay_api::CharacterId> members;
};

// An invitation not yet answered.
struct Invite {
    gameplay_api::CharacterId inviter;
    gameplay_api::CharacterId invitee;
    std::uint32_t ticks_left = 0;
};

// Every party and invitation: a server-only resource, not simulation state (clients see their own party through
// `PartyView`). The rules are its pure methods; an error is the text the player reads.
class PartyBook {
public:
    // The party `character` is in; invalidated by any change to the book.
    [[nodiscard]] const Party* party_of(const gameplay_api::CharacterId& character) const;
    // The invitation waiting for `invitee`; invalidated by any change to the book.
    [[nodiscard]] const Invite* invite_for(const gameplay_api::CharacterId& invitee) const;
    [[nodiscard]] const std::vector<Party>& parties() const {
        return parties_;
    }

    // `inviter` invites `invitee` (a newer invitation replaces an older one for the same invitee).
    [[nodiscard]] std::expected<void, std::string> invite(const gameplay_api::CharacterId& inviter,
                                                          const gameplay_api::CharacterId& invitee,
                                                          std::size_t max_size, std::uint32_t ticks);
    // `invitee` joins the inviter's party, made now with the inviter as leader when it has none. Returns the party id.
    [[nodiscard]] std::expected<std::uint32_t, std::string> accept(const gameplay_api::CharacterId& invitee,
                                                                   std::size_t max_size);
    [[nodiscard]] std::expected<void, std::string> decline(const gameplay_api::CharacterId& invitee);
    // A leader who leaves hands the lead to the member who joined next; a party left with one member ends.
    [[nodiscard]] std::expected<void, std::string> leave(const gameplay_api::CharacterId& member);
    // The leader `leader` removes `member` from its party.
    [[nodiscard]] std::expected<void, std::string> kick(const gameplay_api::CharacterId& leader,
                                                        const gameplay_api::CharacterId& member);
    // One tick: invitations count down and expire.
    void tick();
    // Characters that no longer play leave their party, and their invitations go.
    void keep_only(std::span<const gameplay_api::CharacterId> playing);

private:
    std::uint32_t next_id_ = 0;
    std::vector<Party> parties_;
    std::vector<Invite> invites_;
};

// What a player sees of its party (on `party_view_<character>`; shared, private to the player).
struct PartyView {
    gameplay_api::CharacterId character;
    // Names of the members, the leader first (empty: in no party).
    std::vector<std::string> members;
    // Who invites this character (empty: nobody).
    std::string invited_by;
    // The last refusal of a party request (empty: none).
    std::string notice;
    // Grows with every refusal, so the same text twice is shown twice.
    std::uint32_t notice_serial = 0;

    static constexpr engine_api::NetStateInfo net{.id = "party.view"};
    static void net_fields(auto& self, auto&& field) {
        field("character", self.character);
        field("members", self.members);
        field("invited_by", self.invited_by);
        field("notice", self.notice);
        field("notice_serial", self.notice_serial);
    }
    [[nodiscard]] bool operator==(const PartyView&) const = default;
};

// The entity name of a character's party view.
[[nodiscard]] std::string party_view_name(const gameplay_api::CharacterId& character);
// The entity name of the mark `viewer` sees of party member `member`.
[[nodiscard]] std::string party_mark_name(const gameplay_api::CharacterId& viewer,
                                          const gameplay_api::CharacterId& member);
// The party's HUD line for `view`: the members (leader first, marked), an invitation and the last refusal. Empty:
// nothing to show. Pure.
[[nodiscard]] std::string party_line(const PartyView& view);

// Adds parties and the `party.*` commands.
void install_party(engine_api::App& app);

}  // namespace retreat::modules_party
