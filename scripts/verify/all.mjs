#!/usr/bin/env node
// Every check of Retreat-Modules: THE gate list of this repository (the one place; CLAUDE.md points
// here). The check queue (`node ../Retreat-Engine-3D/scripts/checks/queue_submit.mjs --wait`) runs it
// on a plain clone. The runner is the engine's `scripts/checks/run_checks.mjs`, loaded from the engine
// checkout Cargo.lock pins (the git checkout of `retreat_engine_api`), as Retreat-Arena does; its
// header lists every option.
//
//   node scripts/verify/all.mjs                  the full check (the check queue runs it)
//   node scripts/verify/all.mjs --fast [-- <cargo test args>]   fmt and the tests while working
//   node scripts/verify/all.mjs --list           the plan
//
// To try an engine runner before Cargo.lock pins it, set RETREAT_ENGINE_SCRIPTS to that engine
// checkout's `scripts` folder. The gates are CI's (CLAUDE.md "CI"); modules have no pictures of their
// own (they are checked in the engine sandbox and in the games that load them).

import { execFileSync } from "node:child_process";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath, pathToFileURL } from "node:url";

/** This repository's root; every gate runs from it. */
const MODULES_ROOT = resolve(dirname(fileURLToPath(import.meta.url)), "..", "..");

export const MODULES_GATES = [
  { name: "fmt", pool: "tool", mode: "both", run: ["cargo", "fmt", "--all", "--check"] },
  { name: "test", pool: "cargo", mode: "both", uses: ["target-debug"], run: ["cargo", "test", "--workspace"], fastArgs: [] },
  { name: "clippy", pool: "cargo", uses: ["target-debug"], run: ["cargo", "clippy", "--workspace", "--all-targets", "--", "-D", "warnings"] },
  { name: "manifests", pool: "cargo", uses: ["target-debug"], run: ["cargo", "run", "-q", "-p", "retreat_manifest", "--bin", "check_manifests", "."] },
  // No web build here, so the wasm32 check runs in every full check too.
  { name: "wasm32", pool: "cargo", mode: "both", uses: ["target-wasm32-debug"], run: ["cargo", "check", "--workspace", "--target", "wasm32-unknown-unknown"] },
];

/** The engine checkout Cargo uses for the pinned `retreat_engine_api` commit. */
function engineCheckout() {
  const metadata = JSON.parse(
    execFileSync("cargo", ["metadata", "--format-version", "1", "--locked"], {
      cwd: MODULES_ROOT,
      maxBuffer: 256 * 1024 * 1024,
      windowsHide: true,
    }),
  );
  const api = metadata.packages.find((found) => found.name === "retreat_engine_api");
  if (!api) throw new Error("cargo metadata lists no package `retreat_engine_api`");
  // <checkout>/crates/retreat_engine_api/Cargo.toml
  return join(dirname(api.manifest_path), "..", "..");
}

/** The engine's scripts folder: the pinned checkout's, or RETREAT_ENGINE_SCRIPTS to try another. */
function engineScripts() {
  const override = process.env.RETREAT_ENGINE_SCRIPTS;
  if (override) {
    console.log(`modules checks: using the engine runner in ${override} (RETREAT_ENGINE_SCRIPTS), not the pinned one`);
    return override;
  }
  return join(engineCheckout(), "scripts");
}

if (process.argv[1] && resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  const { runChecks } = await import(pathToFileURL(join(engineScripts(), "checks", "run_checks.mjs")).href);
  const code = await runChecks({
    root: MODULES_ROOT,
    entries: MODULES_GATES,
    argv: process.argv.slice(2),
    title: "modules checks",
    pictureFolders: [],
  });
  process.exit(code);
}
