#pragma once

#include <string>
#include <string_view>

namespace configtext {
// ConfigStore.cpp also builds into test programs that have no translations: without this its messages stay English.
void SetTranslator(std::string (*text)(std::string_view english));
std::string Text(std::string_view english);
}
