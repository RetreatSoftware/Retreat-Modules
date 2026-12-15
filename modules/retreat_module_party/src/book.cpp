#include <algorithm>
#include <format>

#include "retreat_module_party/module.hpp"

namespace retreat::modules_party {

using gameplay_api::CharacterId;

namespace {

[[nodiscard]] bool contains(std::span<const CharacterId> ids, const CharacterId& id) {
    return std::ranges::find(ids, id) != ids.end();
}

[[nodiscard]] std::unexpected<std::string> refusal(const char* text) {
    return std::unexpected(std::string(text));
}

}  // namespace

const Party* PartyBook::party_of(const CharacterId& character) const {
    const auto found = std::ranges::find_if(parties_, [&](const Party& p) { return contains(p.members, character); });
    return found != parties_.end() ? &*found : nullptr;
}

const Invite* PartyBook::invite_for(const CharacterId& invitee) const {
    const auto found = std::ranges::find_if(invites_, [&](const Invite& i) { return i.invitee == invitee; });
    return found != invites_.end() ? &*found : nullptr;
}

std::expected<void, std::string> PartyBook::invite(const CharacterId& inviter, const CharacterId& invitee,
                                                   std::size_t max_size, std::uint32_t ticks) {
    if (inviter == invitee) {
        return refusal("you cannot invite yourself");
    }
    if (const Party* party = party_of(inviter); party != nullptr) {
        if (party->leader != inviter) {
            return refusal("only the party's leader invites");
        }
        if (party->members.size() >= max_size) {
            return std::unexpected(std::format("the party is full ({})", max_size));
        }
    }
    if (party_of(invitee) != nullptr) {
        return refusal("they are already in a party");
    }
    std::erase_if(invites_, [&](const Invite& i) { return i.invitee == invitee; });
    invites_.push_back(Invite{.inviter = inviter, .invitee = invitee, .ticks_left = ticks});
    return {};
}

std::expected<std::uint32_t, std::string> PartyBook::accept(const CharacterId& invitee, std::size_t max_size) {
    const Invite* waiting = invite_for(invitee);
    if (waiting == nullptr) {
        return refusal("you have no invitation");
    }
    const CharacterId inviter = waiting->inviter;
    std::erase_if(invites_, [&](const Invite& i) { return i.invitee == invitee; });
    if (party_of(invitee) != nullptr) {
        return refusal("you are already in a party");
    }
    std::uint32_t id = 0;
    if (const Party* party = party_of(inviter); party != nullptr) {
        if (party->leader != inviter) {
            return refusal("the invitation is no longer valid");
        }
        if (party->members.size() >= max_size) {
            return std::unexpected(std::format("the party is full ({})", max_size));
        }
        id = party->id;
    } else {
        id = ++next_id_;
        parties_.push_back(Party{.id = id, .leader = inviter, .members = {inviter}});
    }
    for (Party& party : parties_) {
        if (party.id == id) {
            party.members.push_back(invitee);
        }
    }
    return id;
}

std::expected<void, std::string> PartyBook::decline(const CharacterId& invitee) {
    if (invite_for(invitee) == nullptr) {
        return refusal("you have no invitation");
    }
    std::erase_if(invites_, [&](const Invite& i) { return i.invitee == invitee; });
    return {};
}

std::expected<void, std::string> PartyBook::leave(const CharacterId& member) {
    const auto party = std::ranges::find_if(parties_, [&](const Party& p) { return contains(p.members, member); });
    if (party == parties_.end()) {
        return refusal("you are not in a party");
    }
    std::erase(party->members, member);
    if (party->leader == member && !party->members.empty()) {
        party->leader = party->members.front();
    }
    if (party->members.size() <= 1) {
        // The last member's own invitations stay (it may still form a new party).
        parties_.erase(party);
    }
    return {};
}

std::expected<void, std::string> PartyBook::kick(const CharacterId& leader, const CharacterId& member) {
    const Party* party = party_of(leader);
    if (party == nullptr) {
        return refusal("you are not in a party");
    }
    if (party->leader != leader) {
        return refusal("only the party's leader removes members");
    }
    if (leader == member) {
        return refusal("leave the party instead");
    }
    if (!contains(party->members, member)) {
        return refusal("they are not in your party");
    }
    return leave(member);
}

void PartyBook::tick() {
    for (Invite& invite : invites_) {
        if (invite.ticks_left > 0) {
            --invite.ticks_left;
        }
    }
    std::erase_if(invites_, [](const Invite& i) { return i.ticks_left == 0; });
}

void PartyBook::keep_only(std::span<const CharacterId> playing) {
    std::vector<CharacterId> gone;
    for (const Party& party : parties_) {
        for (const CharacterId& member : party.members) {
            if (!contains(playing, member)) {
                gone.push_back(member);
            }
        }
    }
    for (const CharacterId& member : gone) {
        // A party that already ended with an earlier leaver has nobody left to take out.
        [[maybe_unused]] const auto left = leave(member);
    }
    std::erase_if(invites_,
                  [&](const Invite& i) { return !contains(playing, i.inviter) || !contains(playing, i.invitee); });
}

}  // namespace retreat::modules_party
