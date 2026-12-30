#pragma once

// Three crashes of the stock game (docs/fixes/crash-guards.md), all at plugin load.
namespace fusionfixes::crashguards {
    void InstallLooseItemCollision();
    void InstallHandPoses();
    // Main::StartUp makes the first listing of loose files, after every plugin has loaded.
    void InstallArchiveFolders();
    void InstallSeatOfNoOne();
    void InstallUnloadedWhileAnimating();
}
