#pragma once

#import <Foundation/Foundation.h>

@class AudioAPIHost;

/// The host the latest `AudioAPIInstaller.install()` created, or nil before the first install.
/// Main thread or JS thread; NitroUI runs JavaScript on the main thread.
AudioAPIHost *_Nullable NitroAudioAPICurrentHost(void);
