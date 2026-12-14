// Gameplay messages: written and read in the SAME tick (writer's set before reader's set, schedule.hpp). Not the
// engine's TickMessages, which hands a message over one tick later.
//
// Rules: `add_message<T>(app)` registers a type (safe to call again). `write` at any time (systems, and commands
// between ticks). Readers run every tick and read the whole list, even when they then ignore it. The list is cleared
// at the end of every fixed tick (system `gameplay.clear_messages`, FixedLast), replay and catch-up ticks included,
// so a message is never seen twice and never rewound. A message written after its reader ran is dropped.
//
// PORTING FROM BEVY: Bevy carried a message over to the next frame, this does not. A reader must be in a gameplay set
// after its writer's set; tests read from FixedUpdate after `gameplay.respawned`, never from Update; no reader in
// FixedLast.
#pragma once

#include <map>
#include <typeindex>
#include <utility>
#include <vector>

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/world.hpp"

namespace retreat::gameplay_api {

template <class T>
class Messages {
public:
    void write(T message) {
        messages_.push_back(std::move(message));
    }
    // Invalidated by write(); read_messages hands out a copy.
    [[nodiscard]] const std::vector<T>& read() const {
        return messages_;
    }
    void clear() {
        messages_.clear();
    }

private:
    std::vector<T> messages_;
};

// Every registered message type (a resource).
struct MessageRegistry {  // NOLINT(bugprone-exception-escape): the implicit move of std::map may allocate
    using Clear = void (*)(engine_api::World&);
    std::map<std::type_index, Clear> clears;
};

namespace detail {
template <class T>
void clear_messages_of(engine_api::World& world) {
    world.resource<Messages<T>>().clear();
}
}  // namespace detail

// Makes `world.resource<Messages<T>>()` exist and be cleared every tick (needs add_gameplay_contract for the clear).
template <class T>
void add_message(engine_api::App& app) {
    engine_api::World& world = app.world();
    world.init_resource<Messages<T>>();
    world.init_resource<MessageRegistry>().clears.emplace(std::type_index(typeid(T)), &detail::clear_messages_of<T>);
}

// Shorthands for systems and commands.
template <class T>
void write_message(engine_api::World& world, T message) {
    world.resource<Messages<T>>().write(std::move(message));
}
// A copy, so the caller may write T (or anything) while walking it.
template <class T>
[[nodiscard]] std::vector<T> read_messages(engine_api::World& world) {
    return world.resource<Messages<T>>().read();
}

}  // namespace retreat::gameplay_api
