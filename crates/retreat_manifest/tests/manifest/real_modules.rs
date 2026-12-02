//! The modules checked into this repository must all satisfy manifest v1.

use retreat_manifest::workspace::validate_workspace;
use std::path::Path;

#[test]
fn every_module_in_this_repository_is_valid() {
    let root = Path::new(env!("CARGO_MANIFEST_DIR")).join("../..");
    let report = validate_workspace(&root);
    let problems: Vec<String> = report.problems.iter().map(|p| p.to_string()).collect();
    assert!(problems.is_empty(), "{}", problems.join("\n"));
    assert!(
        report.modules.len() >= 7,
        "expected the seven shipped modules"
    );
}

/// Modules known to do the same job (two inventory models, two health models, two ways of
/// spawning `player_<id>` bodies) must declare it, so the resolver refuses selecting both.
#[test]
fn modules_that_do_the_same_job_declare_a_conflict() {
    let root = Path::new(env!("CARGO_MANIFEST_DIR")).join("../..");
    let report = validate_workspace(&root);
    let conflicts_of = |id: &str| -> Vec<String> {
        report
            .modules
            .iter()
            .find(|module| module.manifest.id == id)
            .unwrap_or_else(|| panic!("module `{id}` is missing from this repository"))
            .manifest
            .conflicts
            .clone()
    };
    for (one, other) in [
        ("grid_inventory", "inventory"),
        ("crawler_health", "health"),
        ("player_spawn", "players"),
    ] {
        let declared = conflicts_of(one).iter().any(|id| id == other)
            || conflicts_of(other).iter().any(|id| id == one);
        assert!(
            declared,
            "`{one}` and `{other}` cannot run in one game; add `conflicts` (manifest v2) to one of them"
        );
    }
}

#[test]
fn a_wrong_root_is_a_plain_error() {
    let report = validate_workspace(Path::new("/definitely/not/here"));
    assert_eq!(report.problems.len(), 1);
    assert!(
        report.problems[0]
            .message
            .contains("Retreat-Modules checkout root")
    );
}
