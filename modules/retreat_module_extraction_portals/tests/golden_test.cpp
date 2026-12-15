// The extraction dice against the Rust ones: `migration/reference/selection.json` `extraction_openings` holds, for 16
// configurations and seeds, what `open_by_chance` did over 30 checks (which portals the test closed first, which spots
// opened) and the next number of the simulation RNG afterwards, as the frozen Rust build produced them. This replays
// the same harness (migration/reference/dump_source/select.rs.txt, `extraction_portals`). Native only (it reads the
// repository's file).
#include <gtest/gtest.h>

#include <fstream>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

#include "retreat_coresdk_rng/rng.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/simulation_rng.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/expedition.hpp"
#include "retreat_module_extraction_portals/module.hpp"

namespace retreat::modules_extraction_portals {
namespace {

namespace api = engine_api;
using Json = nlohmann::ordered_json;

Json golden() {
    std::ifstream stream(RETREAT_MODULES_ROOT "/migration/reference/selection.json", std::ios::binary);
    return Json::parse(stream, nullptr, false);
}

// The Rust harness's `area`: a 80 x 80 square around x.
gameplay_api::Area dungeon_area(int index) {
    const float x = 200.0F * static_cast<float>(index + 1);
    return {.id = {"d" + std::to_string(index)},
            .name = "d" + std::to_string(index),
            .rules = {.safe = false, .pvp = true, .tier = 1, .max_entry_level = std::nullopt},
            .min = {x - 40.0F, -40.0F},
            .max = {x + 40.0F, 40.0F},
            .home = false};
}

TEST(ExtractionGolden, TheDiceOpenTheSameSpotsAsTheRustModule) {
    const Json reference = golden();
    ASSERT_FALSE(reference.is_discarded()) << "migration/reference/selection.json is missing";
    const Json& cases = reference.at("extraction_openings");
    ASSERT_EQ(cases.size(), 16U);
    for (const Json& expected : cases) {
        const auto seed = expected.at("seed").get<std::uint64_t>();
        const auto areas = expected.at("areas").get<int>();
        const auto per_area = expected.at("spots_per_area").get<int>();
        const std::string label = "areas " + std::to_string(areas) + ", per area " + std::to_string(per_area) +
                                  ", chance " + std::to_string(expected.at("open_chance_percent").get<int>()) +
                                  ", seed " + std::to_string(seed);
        api::App app;
        ExtractionPortalsConfig config;
        config.open_chance_percent = expected.at("open_chance_percent").get<std::uint32_t>();
        config.max_open_per_area = expected.at("max_open_per_area").get<std::uint32_t>();
        config.check_seconds = 0.015625F;
        app.insert_resource(config);
        install_extraction_portals(app);
        ASSERT_TRUE(app.finish().has_value());
        api::World& world = app.world();
        gameplay_api::MapAreas map;
        gameplay_api::ExtractionSpots spots;
        for (int a = 0; a < areas; ++a) {
            map.areas.push_back(dungeon_area(a));
            for (int s = 0; s < per_area; ++s) {
                spots.spots.push_back(
                    {.name = "a" + std::to_string(a) + "_p" + std::to_string(s),
                     .feet = {200.0F * static_cast<float>(a + 1) + static_cast<float>(s), 0.0F, 0.0F}});
            }
        }
        world.insert_resource(map);
        world.insert_resource(spots);
        world.insert_resource(api::SimulationRng::from_seed(seed));
        auto gen = coresdk_rng::RetreatRng::from_seed(seed + 8000);
        std::size_t check_index = 0;
        for (const Json& check : expected.at("checks")) {
            const std::string where = label + ", check " + std::to_string(check_index++);
            std::vector<std::string> closed;
            for (const auto& open : open_portals(world)) {
                if (gen.next_u64() % 4 == 0) {
                    world.despawn(open.entity);
                    closed.push_back(open.portal.spot);
                }
            }
            EXPECT_EQ(closed, check.at("closed_first").get<std::vector<std::string>>()) << where;
            std::vector<api::Entity> before;
            for (const auto& open : open_portals(world)) {
                before.push_back(open.entity);
            }
            open_by_chance(world);
            std::vector<std::string> opened;
            for (const auto& open : open_portals(world)) {
                if (std::ranges::find(before, open.entity) == before.end()) {
                    opened.push_back(open.portal.spot);
                }
            }
            EXPECT_EQ(opened, check.at("opened").get<std::vector<std::string>>()) << where;
        }
        EXPECT_EQ(std::to_string(world.resource<api::SimulationRng>().rng.next_u64()),
                  expected.at("next_u64_after").get<std::string>())
            << label;
    }
}

}  // namespace
}  // namespace retreat::modules_extraction_portals
