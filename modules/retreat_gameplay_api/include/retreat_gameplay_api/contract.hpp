// What every module that uses a contract type calls (port of `add_gameplay_contract` in lib.rs).
#pragma once

#include "retreat_engine_api/app.hpp"

namespace retreat::gameplay_api {

// Registers the shared components, messages, resources and the gameplay sets. Safe to call more than once: the data
// the game inserted is validated on every call (FatalError saying what is wrong), everything else happens once.
void add_gameplay_contract(engine_api::App& app);

}  // namespace retreat::gameplay_api
