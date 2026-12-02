#pragma once

// The NitroAudioAPIDSP target exists only to compile the DSP sources with -O3 (SwiftPM has no
// per-file flags) and exports no headers of its own: the main target includes them from
// shared/common/cpp. SwiftPM needs a public headers directory that ships, hence this file.
