// Ports of the Rust tests of retreat_module_wallet (crates/retreat_module_wallet/tests/wallet/main.rs):
//   a_deposit_moves_all_carried_gold_into_the_balance_in_one_save
//   a_withdrawal_needs_the_balance_and_room_in_the_bag
//   away_from_the_deposit_nothing_happens_and_the_balance_comes_back_next_time
//   every_character_of_the_account_in_every_world_shares_one_balance
//   two_worlds_depositing_at_the_same_moment_never_lose_or_double_gold
// plus the C++-only cases at the end.
#include <gtest/gtest.h>

#include <memory>
#include <optional>
#include <utility>

#include "harness.hpp"

namespace retreat::modules_wallet::testing {
namespace {

// The shared records of every world, where one other world's write lands at the moment the next commit is checked: two
// worlds depositing at the same moment.
struct OtherWorldWrite {
    std::optional<std::pair<RecordKey, std::uint64_t>> pending;
};

class RacingBackend final : public engine_store::RecordBackend {
public:
    RacingBackend(std::unique_ptr<engine_store::SharedMemoryRecordBackend> records,
                  std::shared_ptr<OtherWorldWrite> write)
        : records_(std::move(records)), write_(std::move(write)) {}

    [[nodiscard]] std::expected<std::optional<std::string>, std::string> read(const RecordKey& key) const override {
        return records_->read(key);
    }
    [[nodiscard]] std::expected<std::vector<std::string>, std::string> parts(std::string_view owner) const override {
        return records_->parts(owner);
    }
    [[nodiscard]] std::expected<void, engine_store::RecordCommitError> commit(
        std::span<const engine_store::RecordExpectation> expected,
        std::span<const engine_store::RecordChange> changes) override {
        if (write_->pending) {
            const auto [key, balance] = *write_->pending;
            write_->pending.reset();
            const std::vector<engine_store::RecordChange> other{engine_store::RecordChange{
                .kind = engine_store::RecordChange::Kind::Put,
                .key = key,
                .text = engine_store::encode_record(key, 1, engine_store::Json::object({{"balance", balance}}))}};
            const auto landed = records_->commit({}, other);
            if (!landed) {
                return landed;
            }
        }
        return records_->commit(expected, changes);
    }
    [[nodiscard]] std::string location() const override {
        return "racing memory";
    }

private:
    std::unique_ptr<engine_store::SharedMemoryRecordBackend> records_;
    std::shared_ptr<OtherWorldWrite> write_;
};

TEST(Wallet, ADepositMovesAllCarriedGoldIntoTheBalanceInOneSave) {
    Game game;
    game.start(0.0F, 150);
    game.ok("assert.wallet_balance 0");
    game.ok("wallet.deposit");
    game.tick();
    game.ok("assert.wallet_balance 150");
    EXPECT_EQ(game.carried(), 0U);
    EXPECT_EQ(game.saved("account/ada", std::string(wallet_record_part))["balance"], 150);
    EXPECT_EQ(game.saved("character/ada-1", "test_bag")["items"].size(), 0U);
    EXPECT_NE(game.refusal("wallet.deposit").find("carry no gold"), std::string::npos);
}

TEST(Wallet, AWithdrawalNeedsTheBalanceAndRoomInTheBag) {
    Game game;
    game.start(0.0F, 300);
    game.ok("wallet.deposit");
    game.tick();
    EXPECT_NE(game.refusal("wallet.withdraw 301").find("only 300"), std::string::npos);
    // The 2 x 2 bag holds four stacks of 100 at most.
    game.ok("wallet.withdraw 120");
    game.ok("assert.wallet_balance 180");
    EXPECT_EQ(game.carried(), 120U);
    EXPECT_EQ(game.saved("account/ada", std::string(wallet_record_part))["balance"], 180);
    game.ok("wallet.withdraw 180");
    game.ok("wallet.deposit");
    game.tick();
    game.ok("assert.wallet_balance 300");
}

TEST(Wallet, AwayFromTheDepositNothingHappensAndTheBalanceComesBackNextTime) {
    Game game;
    const engine_api::Entity body = game.start(0.0F, 40);
    game.ok("wallet.deposit");
    game.app.world().get<engine_api::Transform>(body).translation.x = 8.0F;
    EXPECT_NE(game.refusal("wallet.withdraw 10").find("walk up to the gold deposit"), std::string::npos);
    game.app.world().despawn(body);
    game.tick();
    game.spawn_body(character(), "character_ada-1_2", 0.0F);
    game.tick();
    game.ok("assert.wallet_balance 40");
}

TEST(Wallet, EveryCharacterOfTheAccountInEveryWorldSharesOneBalance) {
    const engine_store::SharedMemoryRecordBackend shared;
    Game one{engine_store::RecordStore(shared.share())};
    Game two{engine_store::RecordStore(shared.share())};
    const auto ada = character_of_ada(1, "Ada");
    const auto ann = character_of_ada(2, "Ann");
    one.start(ada, 0.0F, 150);
    two.start(ann, 0.0F, 60);
    one.ok("wallet.deposit");
    two.ok("wallet.deposit");
    two.ok("assert.wallet_balance 210");
    // World one shows world two's deposit after a moment.
    one.ticks(refresh_ticks);
    one.ok("assert.wallet_balance 210");
    // Ann takes out more than she put in.
    two.ok("wallet.withdraw 100");
    EXPECT_EQ(two.carried_by(ann), 100U);
    one.ticks(refresh_ticks);
    one.ok("assert.wallet_balance 110");
    const engine_store::RecordStore store(shared.share());
    const auto balance = store.read(RecordKey{.owner = "account/ada", .part = std::string(wallet_record_part)});
    if (!balance.has_value() || !balance->has_value()) {
        FAIL() << "balance is empty";
    }
    EXPECT_EQ((*balance)->data["balance"], 110);
    const auto per_character =
        store.read(RecordKey{.owner = "character/ada-1", .part = std::string(wallet_record_part)});
    if (!per_character.has_value()) {
        FAIL() << "per_character is empty";
    }
    EXPECT_FALSE(per_character->has_value()) << "no balance per character";
}

TEST(Wallet, TwoWorldsDepositingAtTheSameMomentNeverLoseOrDoubleGold) {
    const engine_store::SharedMemoryRecordBackend shared;
    const auto other_world = std::make_shared<OtherWorldWrite>();
    Game one{engine_store::RecordStore(std::make_unique<RacingBackend>(shared.share(), other_world))};
    const auto ada = character_of_ada(1, "Ada");
    one.start(ada, 0.0F, 150);
    // World two deposits 60 between world one reading the balance (0) and writing it.
    other_world->pending = std::pair{wallet_key(ada.account), std::uint64_t{60}};
    const std::string why = one.refusal("wallet.deposit");
    EXPECT_NE(why.find("another of your characters"), std::string::npos) << why;
    EXPECT_EQ(one.carried_by(ada), 150U) << "nothing moved";
    one.ok("assert.wallet_balance 60");
    // Trying again adds to what is saved now.
    one.ok("wallet.deposit");
    one.ok("assert.wallet_balance 210");
    EXPECT_EQ(one.carried_by(ada), 0U);
    const engine_store::RecordStore store(shared.share());
    const auto balance = store.read(wallet_key(ada.account));
    if (!balance.has_value() || !balance->has_value()) {
        FAIL() << "balance is empty";
    }
    EXPECT_EQ((*balance)->data["balance"], 210);
    const auto bag = store.read(RecordKey{.owner = "character/ada-1", .part = "test_bag"});
    if (!bag.has_value() || !bag->has_value()) {
        FAIL() << "bag is empty";
    }
    EXPECT_TRUE((*bag)->data["items"].empty());
}

// C++ only: the panel shows only while the character stands at a deposit spot.
TEST(Wallet, ThePanelShowsOnlyAtADepositSpot) {
    Game game;
    const engine_api::Entity body = game.start(0.0F, 0);
    game.app.run_schedule(engine_api::Schedule::Update);
    EXPECT_TRUE(game.app.world().resource<engine_api::UiPanels>().is_visible(panel_id));
    game.app.world().get<engine_api::Transform>(body).translation.x = 8.0F;
    game.app.run_schedule(engine_api::Schedule::Update);
    EXPECT_FALSE(game.app.world().resource<engine_api::UiPanels>().is_visible(panel_id));
}

// C++ only: a wallet goes when its character stops playing, and a script without a character hears about a refusal.
TEST(Wallet, AWalletGoesWithItsCharacterAndAScriptWithoutOneIsTold) {
    Game game;
    const engine_api::Entity body = game.start(0.0F, 10);
    EXPECT_TRUE(gameplay_api::named_entity(game.app.world(), "wallet_ada-1").has_value());
    game.app.world().despawn(body);
    game.tick();
    EXPECT_FALSE(gameplay_api::named_entity(game.app.world(), "wallet_ada-1").has_value());
    EXPECT_NE(game.error_of("wallet.deposit").find("not playing a character"), std::string::npos);
}

}  // namespace
}  // namespace retreat::modules_wallet::testing
