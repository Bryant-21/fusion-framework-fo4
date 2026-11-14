#pragma once
// Gamepad routing for MOD SETTINGS (sidebar + page body), on top of ImGui's own nav:
// - a page's own child windows are entered as soon as the D-pad reaches them, so focus moves item by item;
// - Up/Down at the edge of such a child continues to the next item outside it (search bar <-> list);
// - Left that would leave the body (or hits its left edge) goes to the sidebar entry of the open page;
// - B in the body goes to that entry too; the host closes on B from the sidebar.
// - Right from the sidebar goes to the body's last focused control, else the page's first.
// - Up from the top of the sidebar or the body goes to the header's search box (focused, not activated).
// Mouse and keyboard input are left alone.
namespace fusionui::client::settingsnav {
    // Call right after BeginChild of the sidebar / the page body, every frame.
    void BeginSidebar();
    void BeginBody();
    // Call right after the sidebar item of the open page; the last one drawn wins.
    void NoteSelected();
    // Call after the header bar with its search box's id (0 when it has none).
    void NoteSearch(unsigned int id);
    // Call once per frame after both children ended. `back` is an unclaimed B press. True when B was used.
    bool Route(bool back);
}
