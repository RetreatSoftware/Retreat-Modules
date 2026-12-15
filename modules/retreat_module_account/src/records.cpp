#include "retreat_module_account/records.hpp"

#include <format>
#include <map>
#include <optional>
#include <utility>
#include <variant>

#include "retreat_gameplay_api/account.hpp"

namespace retreat::modules_account {

namespace {

using engine_store::Json;
using engine_store::RecordBatch;
using engine_store::RecordErrorCode;
using engine_store::RecordKey;
using engine_store::RecordStore;
using engine_store::StoredRecord;
using gameplay_api::AccountId;
using gameplay_api::CharacterId;

// One character as its account lists it.
struct AccountCharacter {
    std::string id;
    std::string name;
    std::string world;
};

struct AccountRecord {
    std::vector<AccountCharacter> characters;
    // The number of the next character (`<account>-<number>`); never reused.
    std::uint32_t next_number = 0;
};

struct CharacterRecord {
    std::string name;
    std::string account;
    std::string world;
};

struct WorldNames {  // NOLINT(bugprone-exception-escape): the implicit move of std::map may allocate
    // Lowercase name -> character id.
    std::map<std::string, std::string> names;
};

[[nodiscard]] std::string world_owner(const std::string& world) {
    return "world/" + world;
}

// The key of a character name in a world's name list: lowercase (names are unique ignoring case).
[[nodiscard]] std::string name_key(std::string_view name) {
    return account_id_for_login(name).value;
}

// ---- JSON as the Rust build's serde derives read and write it ----

[[nodiscard]] std::expected<std::string, std::string> text_field(const Json& object, const char* field) {
    const auto found = object.find(field);
    if (found == object.end()) {
        return std::unexpected(std::format("missing field `{}`", field));
    }
    if (!found->is_string()) {
        return std::unexpected(std::format("invalid type for `{}`: expected a string", field));
    }
    return found->get<std::string>();
}

[[nodiscard]] std::expected<AccountRecord, std::string> account_from_json(const Json& data) {
    if (!data.is_object()) {
        return std::unexpected("expected a struct AccountRecord");
    }
    AccountRecord record;
    const auto list = data.find("characters");
    if (list == data.end()) {
        return std::unexpected("missing field `characters`");
    }
    if (!list->is_array()) {
        return std::unexpected("invalid type for `characters`: expected a sequence");
    }
    for (const Json& entry : *list) {
        if (!entry.is_object()) {
            return std::unexpected("invalid type for a character: expected a struct AccountCharacter");
        }
        const auto id = text_field(entry, "id");
        const auto name = text_field(entry, "name");
        const auto world = text_field(entry, "world");
        if (!id) {
            return std::unexpected(id.error());
        }
        if (!name) {
            return std::unexpected(name.error());
        }
        if (!world) {
            return std::unexpected(world.error());
        }
        record.characters.push_back(AccountCharacter{.id = *id, .name = *name, .world = *world});
    }
    const auto next = data.find("next_number");
    if (next == data.end()) {
        return std::unexpected("missing field `next_number`");
    }
    if (!next->is_number_unsigned() || next->get<std::uint64_t>() > UINT32_MAX) {
        return std::unexpected("invalid value for `next_number`: expected a u32");
    }
    record.next_number = next->get<std::uint32_t>();
    return record;
}

[[nodiscard]] Json account_to_json(const AccountRecord& record) {
    Json characters = Json::array();
    for (const AccountCharacter& character : record.characters) {
        characters.push_back(Json{{"id", character.id}, {"name", character.name}, {"world", character.world}});
    }
    return Json{{"characters", std::move(characters)}, {"next_number", record.next_number}};
}

[[nodiscard]] Json character_to_json(const CharacterRecord& record) {
    return Json{{"account", record.account}, {"name", record.name}, {"world", record.world}};
}

[[nodiscard]] std::expected<WorldNames, std::string> names_from_json(const Json& data) {
    if (!data.is_object()) {
        return std::unexpected("expected a struct WorldNames");
    }
    const auto names = data.find("names");
    if (names == data.end()) {
        return std::unexpected("missing field `names`");
    }
    if (!names->is_object()) {
        return std::unexpected("invalid type for `names`: expected a map");
    }
    WorldNames record;
    for (const auto& [key, value] : names->items()) {
        if (!value.is_string()) {
            return std::unexpected("invalid type for a name: expected a string");
        }
        record.names.emplace(key, value.get<std::string>());
    }
    return record;
}

[[nodiscard]] Json names_to_json(const WorldNames& record) {
    Json names = Json::object();
    for (const auto& [key, id] : record.names) {
        names[key] = id;
    }
    return Json{{"names", std::move(names)}};
}

// ---- reading ----

// The record at `key` and the stored record it came from (for `expect_unchanged`); `Record` when it is absent.
template <class Record, class FromJson>
[[nodiscard]] std::expected<std::pair<Record, std::optional<StoredRecord>>, std::string> read_as_stored(
    const RecordStore& store, const std::string& owner, FromJson from_json) {
    const RecordKey key{.owner = owner, .part = record_part};
    const auto read = store.read(key);
    if (!read) {
        return std::unexpected(read.error().message);
    }
    if (!read->has_value()) {
        return std::pair<Record, std::optional<StoredRecord>>{Record{}, std::nullopt};
    }
    const StoredRecord& stored = **read;
    if (const auto newer = stored.check_not_newer_than(key, record_version); !newer) {
        return std::unexpected(newer.error().message);
    }
    auto parsed = from_json(stored.data);
    if (!parsed) {
        return std::unexpected(
            std::format("record `{}` does not hold what the account module wrote ({}); fix or delete it", key.to_text(),
                        parsed.error()));
    }
    return std::pair<Record, std::optional<StoredRecord>>{*std::move(parsed), stored};
}

[[nodiscard]] AttemptFailure refused(std::string message) {
    return AttemptFailure{.conflict = false, .message = std::move(message)};
}

[[nodiscard]] std::expected<void, AttemptFailure> written(
    const std::expected<void, engine_store::RecordError>& result) {
    if (result) {
        return {};
    }
    if (result.error().code == RecordErrorCode::Conflict) {
        return std::unexpected(AttemptFailure{.conflict = true, .message = {}});
    }
    return std::unexpected(refused(result.error().message));
}

[[nodiscard]] std::size_t characters_of_world(const AccountRecord& record, const std::string& world) {
    std::size_t count = 0;
    for (const AccountCharacter& character : record.characters) {
        if (character.world == world) {
            count += 1;
        }
    }
    return count;
}

[[nodiscard]] std::expected<CharacterSummary, AttemptFailure> try_create_character(RecordStore& store,
                                                                                   const AccountConfig& config,
                                                                                   const AccountId& account,
                                                                                   std::string_view name) {
    const std::string account_owner = gameplay_api::account_record_owner(account);
    auto account_read = read_as_stored<AccountRecord>(store, account_owner, &account_from_json);
    if (!account_read) {
        return std::unexpected(refused(account_read.error()));
    }
    auto& [record, account_seen] = *account_read;
    if (characters_of_world(record, config.world) >= config.max_characters) {
        return std::unexpected(refused(std::format(
            "an account has at most {} characters in this world; delete one first", config.max_characters)));
    }
    const std::string names_owner = world_owner(config.world);
    auto names_read = read_as_stored<WorldNames>(store, names_owner, &names_from_json);
    if (!names_read) {
        return std::unexpected(refused(names_read.error()));
    }
    auto& [names, names_seen] = *names_read;
    if (names.names.contains(name_key(name))) {
        return std::unexpected(refused(std::format("the name {} is taken in this world", name)));
    }
    record.next_number += 1;
    const CharacterId id{.value = std::format("{}-{}", account.value, record.next_number)};
    record.characters.push_back(AccountCharacter{.id = id.value, .name = std::string(name), .world = config.world});
    names.names[name_key(name)] = id.value;
    const CharacterRecord character{.name = std::string(name), .account = account.value, .world = config.world};
    const auto result = store.write(
        RecordBatch()
            .expect_unchanged(RecordKey{.owner = account_owner, .part = record_part}, account_seen)
            .expect_unchanged(RecordKey{.owner = names_owner, .part = record_part}, names_seen)
            .put(RecordKey{.owner = account_owner, .part = record_part}, record_version, account_to_json(record))
            .put(RecordKey{.owner = gameplay_api::character_record_owner(id), .part = record_part}, record_version,
                 character_to_json(character))
            .put(RecordKey{.owner = names_owner, .part = record_part}, record_version, names_to_json(names)));
    if (const auto done = written(result); !done) {
        return std::unexpected(done.error());
    }
    return CharacterSummary{.id = id, .name = std::string(name)};
}

[[nodiscard]] std::expected<void, AttemptFailure> try_delete_character(RecordStore& store, const AccountConfig& config,
                                                                       const AccountId& account,
                                                                       const CharacterId& character) {
    const std::string account_owner = gameplay_api::account_record_owner(account);
    auto account_read = read_as_stored<AccountRecord>(store, account_owner, &account_from_json);
    if (!account_read) {
        return std::unexpected(refused(account_read.error()));
    }
    auto& [record, account_seen] = *account_read;
    std::optional<std::size_t> position;
    for (std::size_t index = 0; index < record.characters.size(); ++index) {
        if (record.characters[index].id == character.value && record.characters[index].world == config.world) {
            position = index;
            break;
        }
    }
    if (!position) {
        return std::unexpected(refused(
            std::format("character {} is not one of this account's characters in this world", character.value)));
    }
    const AccountCharacter removed = record.characters[*position];
    record.characters.erase(record.characters.begin() + static_cast<std::ptrdiff_t>(*position));
    const std::string names_owner = world_owner(config.world);
    auto names_read = read_as_stored<WorldNames>(store, names_owner, &names_from_json);
    if (!names_read) {
        return std::unexpected(refused(names_read.error()));
    }
    auto& [names, names_seen] = *names_read;
    names.names.erase(name_key(removed.name));
    return written(store.write(
        RecordBatch()
            .expect_unchanged(RecordKey{.owner = account_owner, .part = record_part}, account_seen)
            .expect_unchanged(RecordKey{.owner = names_owner, .part = record_part}, names_seen)
            .put(RecordKey{.owner = account_owner, .part = record_part}, record_version, account_to_json(record))
            .put(RecordKey{.owner = names_owner, .part = record_part}, record_version, names_to_json(names))
            .remove_owner(gameplay_api::character_record_owner(character))));
}

}  // namespace

std::expected<std::vector<CharacterSummary>, std::string> characters_in_world(const RecordStore& store,
                                                                              const AccountId& account,
                                                                              const std::string& world) {
    auto read = read_as_stored<AccountRecord>(store, gameplay_api::account_record_owner(account), &account_from_json);
    if (!read) {
        return std::unexpected(read.error());
    }
    std::vector<CharacterSummary> listed;
    for (const AccountCharacter& character : read->first.characters) {
        if (character.world == world) {
            listed.push_back(CharacterSummary{.id = CharacterId{.value = character.id}, .name = character.name});
        }
    }
    return listed;
}

std::expected<CharacterSummary, std::string> create_character(RecordStore& store, const AccountConfig& config,
                                                              const AccountId& account, std::string_view name) {
    if (const auto problem = name_problem(name, config.name_length)) {
        return std::unexpected(*problem);
    }
    return decide_until_written<CharacterSummary>([&] { return try_create_character(store, config, account, name); });
}

std::expected<void, std::string> delete_character(RecordStore& store, const AccountConfig& config,
                                                  const AccountId& account, const CharacterId& character) {
    return decide_until_written<std::monostate>([&]() -> std::expected<std::monostate, AttemptFailure> {
               const auto done = try_delete_character(store, config, account, character);
               if (!done) {
                   return std::unexpected(done.error());
               }
               return std::monostate{};
           })
        .transform([](std::monostate) {});
}

}  // namespace retreat::modules_account
