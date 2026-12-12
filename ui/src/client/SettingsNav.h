#pragma once
// Gamepad routing for MOD SETTINGS on top of ImGui's own nav; mouse and keyboard input are left alone.
namespace fusionui::client::settingsnav {
    // Call right after BeginChild of the sidebar / the page body, every frame.
    void BeginSidebar();
    void BeginBody();
    // Call right after the sidebar item of the open page; the last one drawn wins.
    void NoteSelected();
    // Call after the header bar with its search box's id (0 when it has none).
    void NoteSearch(unsigned int id);
    // Around the page links of a mod in the sidebar that is not the open one. EndOtherMod: one was pressed.
    void BeginOtherMod();
    bool EndOtherMod();
    bool InOtherMod();
    void NoteLink(bool pressed);
    // Call once per frame after both children ended. `back` is an unclaimed B press. True when B was used.
    bool Route(bool back);
}
