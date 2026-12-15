// The dependency rule: modules never depend on each other, on engine internals, on a physics library or on `glm`.
// They share types only through contract libraries (port of dependencies.rs, over CMake and #include).
#pragma once

#include <span>
#include <string_view>
#include <vector>

#include "retreat_manifest/problem.hpp"

namespace retreat::modules_manifest {

// What a module, a contract library or a shared library may use besides itself.
[[nodiscard]] std::span<const std::string_view> module_dependencies();
[[nodiscard]] std::span<const std::string_view> contract_dependencies();
[[nodiscard]] std::span<const std::string_view> library_dependencies();
// What the `tests/` folder and the `_test` target of any of them may use besides that: the engine's in-process
// client and server (NetHarness), to check behavior over the network. Never in `include/` or `src/`.
[[nodiscard]] std::span<const std::string_view> test_only_dependencies();

// The contract libraries and the libraries modules share code through (folders of `modules/`): not modules.
[[nodiscard]] std::span<const std::string_view> contract_crates();
[[nodiscard]] std::span<const std::string_view> library_crates();

// One problem per library a `target_link_libraries` of `cmake_text` names that is neither `who` itself, GoogleTest
// nor in `allowed`. A target named `..._test` may also link test_only_dependencies().
[[nodiscard]] std::vector<Problem> check_link_libraries(std::string_view who, std::string_view cmake_text,
                                                        std::span<const std::string_view> allowed);

// One problem per `#include` of a library outside `who` and `allowed`. A path with no `/` is the standard library
// or a file of the folder itself; `gtest/` is for tests.
[[nodiscard]] std::vector<Problem> check_includes(std::string_view who, std::string_view source,
                                                  std::span<const std::string_view> allowed);

}  // namespace retreat::modules_manifest
