#pragma once

// A texture upload copies the pixels straight out of the waiting thread's own memory, which that thread frees as soon
// as its wait ends. The event it waits for is one of 4096 that all graphics requests share in turn, so it can be
// signalled for a newer request, or reset for one before the wait has seen the signal. Only the texture's counter of
// open requests tells when the copy is done.
namespace fusionfixes::textureuploadwait
{
    template <class Upload>
    void WaitUntilCopied(Upload& a_upload)
    {
        while (a_upload.Pending() > 0) {
            const bool signalled = a_upload.WaitForEvent();
            // The game drops the request of a texture that nobody else holds and leaves its counter up, but still signals.
            // Without the signal a copy that began before the others let go may be running.
            if (a_upload.Pending() == 0 || (signalled && a_upload.References() <= 1))
                return;
            // The event may stay signalled, and then the next wait returns at once.
            if (signalled)
                a_upload.Pause();
        }
    }
}
