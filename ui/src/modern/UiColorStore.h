#pragma once
#include <fusionframework/Config.h>

// How GameStyle.cpp, which reads FusionUI.toml, hands the Custom scheme over.
namespace fusionui::uicolors {
    void Read(const fusionframework::config::Document& doc);
    void SetCustom(bool on);
}
