#pragma once
#include "../tes/fusionhud/Abi.h"

#include <string>
#include <vector>

// The control prompts of power armor placement. Fusion HUD draws them as its prompt panel (FUSIONHUD_PromptPanel,
// claimed from this mod's provider advance).
namespace fusionframework::powerarmor::placementhud {

struct Prompt
{
    std::string key;
    std::string label;
};

// Place / Rotate / Distance / Cancel, named after the keys bound in the workshop input context.
std::vector<Prompt> BasePrompts();

// Shows - or, while already shown, re-fills - the panel. It stays up until Hide().
void Show(std::string a_title, std::string a_subtitle, std::vector<Prompt> a_prompts);

// One-off line under the title, drawn in the hostile colour and expiring on its own; a HUD message while no panel shows.
void Status(std::string a_text);

void Hide();

// Fusion HUD accepted the provider: the panel is drawn, so Status can go into it.
void SetHosted();

// UI thread (the provider's advance): claims the panel while placement shows it.
void Claim(FUSIONHUD_Overlays* a_out);

} // namespace fusionframework::powerarmor::placementhud
