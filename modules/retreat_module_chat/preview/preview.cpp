// The module preview of chat: the module with its default numbers. Its script selects `crawler_health` (the demo
// character) and `party` (the second character and `preview.as`) first.
#include "retreat_preview/preview.hpp"

#include "retreat_engine_api/app.hpp"
#include "retreat_module_chat/module.hpp"

namespace retreat::preview {

void preview_chat(engine_api::App& app) {
    modules_chat::install_chat(app);
}

}  // namespace retreat::preview
