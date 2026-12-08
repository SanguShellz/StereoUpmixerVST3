#pragma once
#include "public.sdk/source/vst/vsteditcontroller.h"

namespace stereo_upmixer_vst {

class UpmixerController : public Steinberg::Vst::EditController {
public:
	static Steinberg::FUnknown * createInstance (void *) { return (Steinberg::Vst::IEditController *)new UpmixerController; }
	Steinberg::tresult PLUGIN_API initialize (Steinberg::FUnknown * context) SMTG_OVERRIDE;
	Steinberg::tresult PLUGIN_API setComponentState (Steinberg::IBStream * state) SMTG_OVERRIDE;
	Steinberg::IPlugView * PLUGIN_API createView (Steinberg::FIDString name) SMTG_OVERRIDE;
};

} // namespace stereo_upmixer_vst
