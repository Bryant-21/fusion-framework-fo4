#pragma once
// Pip-Boy model registry: several mods add Pip-Boy models to the vanilla Pip-Boy (Fallout4.esm 021B3B) without
// overriding it. Each registers through Data/F4SE/Plugins/FusionFramework/PipboyModels/<plugin>.json (schema in
// docs/PIPBOY_MODELS.md); at kGameDataReady the framework adds the addons, the shared Model slot and keywords to the
// Pip-Boy, and keeps the player's arm graph in step with the fitted model.
#include <string>

namespace fusionframework::pipboy {
struct Fitted {
    std::string id;     // catalog model id; empty for the vanilla Pip-Boy or none worn
    std::string style;  // the model's catalog "style"; empty when it names none
};

// The model on the player's worn Pip-Boy as of the last check (main thread; refreshed after equips, workbench
// edits and loads).
Fitted FittedModel();
}
