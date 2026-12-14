"""Writes modules/retreat_module_<id>/module.json from crates/retreat_module_<id>/Cargo.toml.

One-off converter of the C++ migration (task M2): the Rust manifest is `[package.metadata.retreat]`.
The only value that changes is `plugin`: the Bevy plugin type becomes the C++ entry point.

    python modules/tools/convert_manifests.py [repository root]
"""

import json
import pathlib
import sys
import tomllib

KEY_ORDER = [
    "manifest_version",
    "id",
    "conflicts",
    "display_name",
    "summary",
    "plugin",
    "commands",
    "actions",
    "requires",
    "engine_api",
    "targets",
    "network_role",
    "config",
]


def convert(cargo_toml: pathlib.Path) -> dict:
    metadata = tomllib.loads(cargo_toml.read_text(encoding="utf-8"))["package"]["metadata"]["retreat"]
    unknown = sorted(set(metadata) - set(KEY_ORDER))
    if unknown:
        raise SystemExit(f"{cargo_toml}: unknown manifest keys {unknown}; add them to KEY_ORDER")
    manifest = {key: metadata[key] for key in KEY_ORDER if key in metadata}
    manifest["plugin"] = f"retreat::modules_{metadata['id']}::install_{metadata['id']}"
    return manifest


def main() -> None:
    root = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else ".")
    sources = sorted(root.glob("crates/retreat_module_*/Cargo.toml"))
    if not sources:
        raise SystemExit(f"no crates/retreat_module_*/Cargo.toml under {root.resolve()}")
    for cargo_toml in sources:
        folder = root / "modules" / cargo_toml.parent.name
        folder.mkdir(parents=True, exist_ok=True)
        text = json.dumps(convert(cargo_toml), indent=2, ensure_ascii=False) + "\n"
        (folder / "module.json").write_text(text, encoding="utf-8", newline="\n")
    print(f"wrote {len(sources)} module.json files")


if __name__ == "__main__":
    main()
