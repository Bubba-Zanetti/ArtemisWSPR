/* ArtemisWSPR: no-op PortAudio ASIO stub.
 *
 * aethercore's PortAudioAsioPath.cpp references the PaAsio_* host-API helpers
 * from PortAudio's ASIO backend. The ArtemisWSPR engine builds PortAudio with
 * ASIO OFF (see Artemis-NXT/CMakeLists.txt, guarded on ARTEMISWSPR_ENGINE_DIR,
 * because the vendored ASIO SDK include paths don't resolve in our configure),
 * so those symbols are otherwise unresolved at link time. The headless WSPR
 * receiver never uses an ASIO device, and with ASIO disabled PortAudio reports
 * no ASIO devices, so PortAudioAsioPath never actually calls these at runtime.
 * These no-op definitions just satisfy the linker.
 *
 * Signatures mirror portaudio/include/pa_asio.h. Types are spelled out with
 * plain ints/longs so this file needs no PortAudio headers on the include path.
 * PaAsio functions use C linkage (extern "C" in pa_asio.h); this is a C file.
 */

typedef int  PaError;       /* paNoError == 0 */
typedef int  PaDeviceIndex;

PaError PaAsio_GetAvailableBufferSizes(PaDeviceIndex device,
                                       long *minBufferSizeFrames,
                                       long *maxBufferSizeFrames,
                                       long *preferredBufferSizeFrames,
                                       long *granularity)
{
    (void)device;
    if (minBufferSizeFrames)       *minBufferSizeFrames = 0;
    if (maxBufferSizeFrames)       *maxBufferSizeFrames = 0;
    if (preferredBufferSizeFrames) *preferredBufferSizeFrames = 0;
    if (granularity)               *granularity = 0;
    return 0;
}

PaError PaAsio_ShowControlPanel(PaDeviceIndex device, void *systemSpecific)
{
    (void)device; (void)systemSpecific;
    return 0;
}

PaError PaAsio_GetInputChannelName(PaDeviceIndex device, int channelIndex,
                                   const char **channelName)
{
    (void)device; (void)channelIndex;
    if (channelName) *channelName = "";
    return 0;
}

PaError PaAsio_GetOutputChannelName(PaDeviceIndex device, int channelIndex,
                                    const char **channelName)
{
    (void)device; (void)channelIndex;
    if (channelName) *channelName = "";
    return 0;
}
