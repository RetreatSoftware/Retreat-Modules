//! Pure rules of rebinding and of the saved document.

use std::collections::BTreeMap;

use retreat_engine_api::InputKey;
use retreat_engine_api::serde_json::{Map, Value, json};

/// The keys of every row after row `changed` got `key`. The changed row has exactly `key`. A row
/// that already had `key` swaps: it loses `key` and gets the changed row's old keys, so one key
/// never silently drives two rows and no row is left without a key by accident.
pub fn rebind(rows: &[Vec<InputKey>], changed: usize, key: InputKey) -> Vec<Vec<InputKey>> {
    let old = &rows[changed];
    rows.iter()
        .enumerate()
        .map(|(index, keys)| {
            if index == changed {
                return vec![key];
            }
            if !keys.contains(&key) {
                return keys.clone();
            }
            let mut kept: Vec<InputKey> =
                keys.iter().copied().filter(|other| *other != key).collect();
            for given in old {
                if *given != key && !kept.contains(given) {
                    kept.push(*given);
                }
            }
            kept
        })
        .collect()
}

/// The saved data: `{"<action>": ["W", ...]}`.
pub fn bindings_to_data(bindings: &BTreeMap<String, Vec<InputKey>>) -> Value {
    let mut data = Map::new();
    for (action, keys) in bindings {
        let names: Vec<&str> = keys.iter().map(|key| key.name()).collect();
        data.insert(action.clone(), json!(names));
    }
    Value::Object(data)
}

/// Reads [`bindings_to_data`] back.
pub fn bindings_from_data(data: &Value) -> Result<BTreeMap<String, Vec<InputKey>>, String> {
    let object = data
        .as_object()
        .ok_or_else(|| format!("the data is not an object: {data}"))?;
    object
        .iter()
        .map(|(action, names)| {
            let keys = names
                .as_array()
                .ok_or_else(|| format!("`{action}` is not a list of key names: {names}"))?
                .iter()
                .map(|name| {
                    name.as_str()
                        .ok_or_else(|| format!("`{action}` holds a non-text key: {name}"))
                        .and_then(InputKey::parse)
                })
                .collect::<Result<Vec<_>, _>>()?;
            Ok((action.clone(), keys))
        })
        .collect()
}

#[cfg(test)]
mod tests {
    use super::*;
    use InputKey::{F, MouseLeft, Q, S, W};

    #[test]
    fn a_free_key_replaces_the_rows_keys_only() {
        let rows = vec![vec![W], vec![S]];
        assert_eq!(rebind(&rows, 0, Q), vec![vec![Q], vec![S]]);
    }

    #[test]
    fn a_taken_key_swaps_the_two_rows() {
        let rows = vec![vec![W], vec![S], vec![F]];
        assert_eq!(rebind(&rows, 0, S), vec![vec![S], vec![W], vec![F]]);
        assert_eq!(rebind(&rows, 0, W), rows);
        let two = vec![vec![MouseLeft], vec![Q, W]];
        assert_eq!(rebind(&two, 0, W), vec![vec![W], vec![Q, MouseLeft]]);
    }

    #[test]
    fn saved_data_round_trips_and_bad_data_says_why() {
        let bindings = BTreeMap::from([("a".to_string(), vec![W, Q]), ("b".to_string(), vec![])]);
        assert_eq!(
            bindings_from_data(&bindings_to_data(&bindings)),
            Ok(bindings)
        );
        let error = bindings_from_data(&json!({"a": ["Nope"]})).unwrap_err();
        assert!(error.contains("unknown key `Nope`"), "{error}");
        assert!(bindings_from_data(&json!(3)).is_err());
    }
}
