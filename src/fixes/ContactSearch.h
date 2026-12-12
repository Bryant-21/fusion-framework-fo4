#pragma once

#include <string>

namespace fusionfixes::contactsearch {
    // Comma-separated names of the mods that asked for it; empty when none did.
    const std::string& RequiredBy();
    void Install();
}
