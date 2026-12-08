#pragma once
#include "pluginterfaces/base/funknown.h"

#define STEREO_UPMIXER_NAME "Stereo Upmixer"
#define STEREO_UPMIXER_VERSION "1.0.0"
#define STEREO_UPMIXER_VENDOR "Stereo Upmixer"

namespace stereo_upmixer_vst {
static const Steinberg::FUID kProcessorUID (0x5B1F3A21, 0x7C2D4E8A, 0x9A11335E, 0x8D427B10);
static const Steinberg::FUID kControllerUID (0x5B1F3A22, 0x7C2D4E8A, 0x9A11335E, 0x8D427B11);
constexpr Steinberg::int32 kStateVersion = 1;
}
