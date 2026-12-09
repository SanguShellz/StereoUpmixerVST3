#pragma once
// Parameter table shared by the processor and the controller.
#include "pluginterfaces/vst/vsttypes.h"
#include <cmath>

namespace stereo_upmixer_vst {

enum ParamId : Steinberg::Vst::ParamID {
	kFront = 0, kCenter, kSide, kRear, kLfe,
	kCrossover, kFocus, kAmount, kCenterFocus, kLowCut, kHighCut,
	kRearShare, kRearDelay, kHighpass, kMode, kSeparation, kBassFeed,
	kNumParams
};

struct ParamDef { const char * name; const char * units; double lo, hi, step, def; };

// Names have no spaces so they can be used as-is in an Equalizer APO "VSTPlugin:" line.
inline const ParamDef & param_def(int id) {
	static const ParamDef kDefs[kNumParams] = {
		{ "Front",       "dB",  -30,   12, 0.5,    0 },
		{ "Center",      "dB",  -30,   12, 0.5,    0 },
		{ "Side",        "dB",  -30,   12, 0.5,    0 },
		{ "Rear",        "dB",  -30,   12, 0.5,    0 },
		{ "LFE",         "dB",  -30,   30, 0.5,    0 },
		{ "Crossover",   "Hz",   40,  300, 5,    100 },
		{ "Focus",       "%",     0,  100, 5,     50 },
		{ "Amount",      "%",     0,  100, 5,     60 },
		{ "CenterFocus", "%",     0,  100, 5,     50 },
		{ "LowCut",      "Hz",  100, 1000, 25,   200 },
		{ "HighCut",     "Hz", 2000,16000, 250, 7000 },
		{ "RearShare",   "%",     0,  100, 5,     50 },
		{ "RearDelay",   "ms",    0,   30, 1,     12 },
		{ "Highpass",    "",      0,    1, 1,      0 },   // 0 = off, 1 = on
		{ "Mode",        "",      0,    3, 1,      0 },   // 0 = Auto (follows the output bus), 1 = 2.1, 2 = 5.1, 3 = 7.1
		{ "Separation",  "%",     0,  100, 5,     50 },
		{ "BassFeed",    "%",     0,  100, 5,      0 },   // 0 = LFE only; >0 also adds the low-passed LFE to the center channel (centre/sub jack: both wires carry bass, as with HeSuVi)
	};
	return kDefs[id];
}

inline int param_steps(int id) { const ParamDef & d = param_def(id); return (int)std::lround((d.hi - d.lo) / d.step); }

inline double plain_from_norm(int id, double n) {
	const ParamDef & d = param_def(id);
	n = n < 0.0 ? 0.0 : (n > 1.0 ? 1.0 : n);
	const int steps = param_steps(id);
	if (steps > 0) n = std::round(n * steps) / steps;
	return d.lo + n * (d.hi - d.lo);
}
inline double norm_from_plain(int id, double plain) {
	const ParamDef & d = param_def(id);
	const double n = (plain - d.lo) / (d.hi - d.lo);
	return n < 0.0 ? 0.0 : (n > 1.0 ? 1.0 : n);
}

} // namespace stereo_upmixer_vst
