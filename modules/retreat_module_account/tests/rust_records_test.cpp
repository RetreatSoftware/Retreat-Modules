// Records the Rust build wrote (copied from Dungeon-Crawler's expedition run, `migration/reference/records_account/`)
// are read and written back byte for byte. Native only: it reads the repository's files.
#include <gtest/gtest.h>

#include <array>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>

#include "harness.hpp"

namespace retreat::modules_account {
namespace {

using testing::Game;
using testing::RecordKey;

struct Fixture {
    const char* file;
    const char* owner;
};
constexpr std::array<Fixture, 3> fixtures = {{{.file = "account_alice.json", .owner = "account/alice"},
                                              {.file = "character_alice-1.json", .owner = "character/alice-1"},
                                              {.file = "world_dev.json", .owner = "world/dev"}}};

[[nodiscard]] std::string fixture_text(const char* file) {
    const std::string path = std::string(RETREAT_MODULES_ROOT) + "/migration/reference/records_account/" + file;
    std::ifstream in(path, std::ios::binary);
    EXPECT_TRUE(in.good()) << path;
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

[[nodiscard]] std::string stored_text(const engine_store::RecordBackend& backend, const std::string& owner) {
    const auto text = backend.read({.owner = owner, .part = "account"});
    return text.has_value() && text->has_value() ? **text : std::string{};
}

TEST(AccountRustRecords, AreReadAndListed) {
    auto backend = std::make_unique<engine_store::SharedMemoryRecordBackend>();
    for (const Fixture& fixture : fixtures) {
        const std::array<engine_store::RecordChange, 1> put = {engine_store::RecordChange{
            .key = {.owner = fixture.owner, .part = "account"}, .text = fixture_text(fixture.file)}};
        ASSERT_TRUE(backend->commit({}, put).has_value());
    }
    const auto reader = backend->share();
    Game game{engine_store::RecordStore(std::move(backend))};
    game.ok("account.login Alice");
    game.ok("assert.account_characters 0 Bob Cid Dee");
    EXPECT_NE(game.error_of("account.create bob").find("is taken"), std::string::npos);
    // Numbers go on where Rust stopped.
    game.ok("account.create Eve");
    EXPECT_EQ(stored_text(*reader, "account/alice"),
              R"({"data":{"characters":[{"id":"alice-1","name":"Bob","world":"dev"},)"
              R"({"id":"alice-2","name":"Cid","world":"dev"},{"id":"alice-3","name":"Dee","world":"dev"},)"
              R"({"id":"alice-4","name":"Eve","world":"dev"}],"next_number":4},)"
              R"("format":1,"owner":"account/alice","part":"account","version":1})");
}

TEST(AccountRustRecords, CppWritesTheSameBytes) {
    auto backend = std::make_unique<engine_store::SharedMemoryRecordBackend>();
    const auto reader = backend->share();
    Game game{engine_store::RecordStore(std::move(backend))};
    game.ok("account.login alice");
    game.ok("account.create Bob");
    game.ok("account.create Cid");
    game.ok("account.create Dee");
    for (const Fixture& fixture : fixtures) {
        EXPECT_EQ(stored_text(*reader, fixture.owner), fixture_text(fixture.file)) << fixture.owner;
    }
}

}  // namespace
}  // namespace retreat::modules_account
