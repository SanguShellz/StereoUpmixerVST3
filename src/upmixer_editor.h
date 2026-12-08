#pragma once
// Native Win32 settings panel (sliders, a Mode drop-down and a Highpass check box). No extra libraries needed.
#include "public.sdk/source/vst/vsteditcontroller.h"

namespace stereo_upmixer_vst {

class UpmixerEditor : public Steinberg::Vst::EditorView {
public:
	explicit UpmixerEditor (Steinberg::Vst::EditController * controller);
	~UpmixerEditor () override;

	Steinberg::tresult PLUGIN_API isPlatformTypeSupported (Steinberg::FIDString type) SMTG_OVERRIDE;
	void attachedToParent () SMTG_OVERRIDE;
	void removedFromParent () SMTG_OVERRIDE;

private:
	struct Impl;
	Impl * impl_ {nullptr};
};

} // namespace stereo_upmixer_vst
