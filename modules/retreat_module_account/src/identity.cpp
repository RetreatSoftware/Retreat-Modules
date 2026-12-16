// The server's dev login: a client's hello token is its login name.
#include <string>

#include "retreat_module_account/module.hpp"

namespace retreat::modules_account {

namespace {
// The prefix of a dev login's player id.
constexpr std::string_view dev_player_prefix = "dev:";
}  // namespace

engine_api::NetIdentityDecision DevNameLogin::check(const engine_api::NetIdentityRequest& request) {
    if (!request.token.has_value()) {
        return engine_api::NetIdentityDecision::deny("no login name in the hello (the client must log in with a name)");
    }
    if (const auto problem = name_problem(*request.token, name_length_)) {
        return engine_api::NetIdentityDecision::deny(*problem);
    }
    return engine_api::NetIdentityDecision::allow(player_id_for_account(account_id_for_login(*request.token)));
}

std::string player_id_for_account(const gameplay_api::AccountId& account) {
    return std::string(dev_player_prefix) + account.value;
}

std::optional<gameplay_api::AccountId> account_of_player_id(std::string_view player_id) {
    if (!player_id.starts_with(dev_player_prefix)) {
        return std::nullopt;
    }
    return gameplay_api::AccountId{.value = std::string(player_id.substr(dev_player_prefix.size()))};
}

}  // namespace retreat::modules_account
