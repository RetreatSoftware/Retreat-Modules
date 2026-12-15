#!/usr/bin/env node
// Every check of Retreat-Modules: THE gate list of this repository (the one place; CLAUDE.md points here). The check
// queue runs exactly `node scripts/verify/all.mjs` on a plain clone. Runner, options and lanes: the engine's
// `scripts/checks/run_checks.mjs`; gate fields: `scripts/checks/gate_list.mjs`.
//
//   node scripts/verify/all.mjs [--risk low|medium]     finished-task check
//   node scripts/verify/all.mjs --fast                  formats and the tests of what changed
//   node scripts/verify/all.mjs --list                  the plan
//
// The C++ gates use `scripts/cpp/cpp.mjs` (the shim of CoreSDK's tool) building in `modules/build/`. The Rust gates
// are those of the frozen crates and are skipped when no Rust input changed. Check logs land in `target/checks/`.

import { existsSync, readFileSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath, pathToFileURL } from "node:url";

import { CPP_SIMULATION_FOLDERS, CPP_SIMULATION_MATH, CPP_VERIFY_SCRIPTS } from "./cpp_lists.mjs";

const SELF = fileURLToPath(import.meta.url);
const ROOT = resolve(SELF, "..", "..", "..");

/**
 * The shared runner's folder: `RETREAT_CHECKS_DIR` (the check queue sets it), else the engine checkout beside this
 * repository or beside a parent of it (a session worktree is a few folders down).
 */
function checksFolder() {
  const set = process.env.RETREAT_CHECKS_DIR;
  if (set && existsSync(join(set, "run_checks.mjs"))) return set;
  for (let folder = ROOT; folder !== dirname(folder); folder = dirname(folder)) {
    const found = join(folder, "Retreat-Engine-3D", "scripts", "checks");
    if (existsSync(join(found, "run_checks.mjs"))) return found;
  }
  throw new Error(`no check runner: clone Retreat-Engine-3D beside ${ROOT} or set RETREAT_CHECKS_DIR to its scripts/checks`);
}

const load = (file) => import(pathToFileURL(join(checksFolder(), file)).href);
const { cppGates } = await load("cpp_gates.mjs");

/** The engine checkout the C++ build compiles (`modules/retreat_deps.cmake`): its web scripts and sandbox assets. */
function engineFolder() {
  if (process.env.RETREAT_ENGINE_DIR) return resolve(process.env.RETREAT_ENGINE_DIR);
  const commit = readFileSync(join(ROOT, "modules", "engine.pin"), "utf8").match(/^commit\s+([0-9a-f]{40})/m)?.[1];
  if (!commit) throw new Error("modules/engine.pin has no `commit <40 hex>` line");
  return join(process.env.RETREAT_ENGINE_CACHE ?? "C:/retreat-tools/engine", commit.slice(0, 12));
}

const ENGINE = engineFolder().replaceAll("\\", "/");
/** The module preview app (`modules/retreat_preview/`), in its build folder; a script selects modules with `# modules:`. */
const CPP_APP = "modules/build/native-debug/retreat_preview/retreat_modules_preview.exe";

/** One preview script in the web build of the app, on one graphics backend. */
const cppBrowserCheck = (stem, backend) => ({
  name: `cpp_browser:${stem}:${backend}`,
  pool: "browser",
  needs: ["cpp_web_page"],
  run: ["node", `${ENGINE}/scripts/web/run_in_browser.mjs`, `scripts/verify/${stem}.cmds`, "--web-dir", "target/web_cpp", "--snapshot-dir", `target/snapshots/web_cpp_${stem}_${backend}`, "--timeout", "600", "--query", `gpu=${backend}`],
});

/** The `players` and `preset_players` scenarios: a server and two clients in real time, client B native or the browser. */
const networkGate = (client) => ({
  name: `cpp_net_modules:${client}`,
  pool: "timing",
  needs: ["cpp_native", "cpp_web_page"],
  run: ["node", `${ENGINE}/scripts/verify/cpp_net_game.mjs`, "--app", CPP_APP, "--scenarios", `scripts/verify/cpp_net_${client}.json`],
  whenChanged: { paths: ["modules/**", "scripts/verify/cpp_net_*.cmds", "scripts/verify/cpp_net_*.json"] },
});

export const RUST_GATES = ["fmt", "test", "clippy", "manifests", "wasm32"];

export const GATES = [
  { name: "fmt", pool: "tool", mode: "both", run: ["cargo", "fmt", "--all", "--check"] },
  { name: "test", pool: "cargo", mode: "both", uses: ["target-debug"], run: ["cargo", "test", "--workspace"], fastArgs: [] },
  { name: "clippy", pool: "cargo", uses: ["target-debug"], run: ["cargo", "clippy", "--workspace", "--all-targets", "--", "-D", "warnings"] },
  { name: "manifests", pool: "cargo", uses: ["target-debug"], run: ["cargo", "run", "-q", "-p", "retreat_manifest", "--bin", "check_manifests", "."] },
  // No web build here, so the wasm32 check runs in every full check too.
  { name: "wasm32", pool: "cargo", mode: "both", uses: ["target-wasm32-debug"], run: ["cargo", "check", "--workspace", "--target", "wasm32-unknown-unknown"] },
  ...cppGates({ verify: CPP_VERIFY_SCRIPTS, app: CPP_APP, simulationMath: CPP_SIMULATION_MATH, simulationFolders: CPP_SIMULATION_FOLDERS }),
  { name: "cpp_web_page", pool: "tool", minRisk: "high", needs: ["cpp_web"], run: ["node", `${ENGINE}/scripts/web/build_web.mjs`, "--cpp", "web-dev", "--app", "retreat_modules_preview", "--title", "Retreat Module Preview", "--build-dir", "modules/build/web-dev/retreat_preview", "--assets", `${ENGINE}/sandbox/assets`, "--no-build"] },
  // The character movement of two players, a native and a browser client, on a C++ server (timed: real time).
  { name: "cpp_net_movement", pool: "timing", minRisk: "high", needs: ["cpp_native", "cpp_web_page"], run: ["node", `${ENGINE}/scripts/verify/cpp_net_game.mjs`, "--app", CPP_APP, "--scenarios", "scripts/verify/cpp_net_movement/scenarios.json"] },
  ...CPP_VERIFY_SCRIPTS.flatMap((stem) => [cppBrowserCheck(stem, "webgpu"), cppBrowserCheck(stem, "webgl2")]),
  networkGate("native"),
  networkGate("browser"),
];

if (process.argv[1] && resolve(process.argv[1]) === SELF) {
  const { runChecks } = await load("run_checks.mjs");
  process.exit(await runChecks({ root: ROOT, entries: GATES, frozenRust: RUST_GATES, argv: process.argv.slice(2), title: "modules checks", pictureFolders: [] }));
}
