// The module preview of account: the login and character screens on records kept in memory, so every run starts with
// an empty world. No network and no body: `account.login <name>` logs the solo player in and Play only marks the
// character as played.
#include "retreat_preview/preview.hpp"

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_store/record_store.hpp"
#include "retreat_module_account/module.hpp"

namespace retreat::preview {

void preview_account(engine_api::App& app) {
    app.insert_resource(engine_store::RecordStore::in_memory());
    modules_account::install_account(app);
}

}  // namespace retreat::preview
