#pragma once
#include "public.sdk/source/vst/vstaudioeffect.h"
#include "stereo_upmixer_core.h"
#include "upmixer_params.h"
#include "upmixer_presets.h"
#include <vector>

namespace stereo_upmixer_vst {

class UpmixerProcessor : public Steinberg::Vst::AudioEffect {
public:
	UpmixerProcessor();
	static Steinberg::FUnknown * createInstance (void *) { return (Steinberg::Vst::IAudioProcessor *)new UpmixerProcessor; }

	Steinberg::tresult PLUGIN_API initialize (Steinberg::FUnknown * context) SMTG_OVERRIDE;
	Steinberg::tresult PLUGIN_API setBusArrangements (Steinberg::Vst::SpeakerArrangement * inputs, Steinberg::int32 numIns,
	                                                  Steinberg::Vst::SpeakerArrangement * outputs, Steinberg::int32 numOuts) SMTG_OVERRIDE;
	Steinberg::tresult PLUGIN_API canProcessSampleSize (Steinberg::int32 symbolicSampleSize) SMTG_OVERRIDE;
	Steinberg::tresult PLUGIN_API setupProcessing (Steinberg::Vst::ProcessSetup & newSetup) SMTG_OVERRIDE;
	Steinberg::tresult PLUGIN_API terminate () SMTG_OVERRIDE;
	Steinberg::tresult PLUGIN_API setActive (Steinberg::TBool state) SMTG_OVERRIDE;
	Steinberg::tresult PLUGIN_API process (Steinberg::Vst::ProcessData & data) SMTG_OVERRIDE;
	Steinberg::uint32 PLUGIN_API getLatencySamples () SMTG_OVERRIDE;
	Steinberg::tresult PLUGIN_API setState (Steinberg::IBStream * state) SMTG_OVERRIDE;
	Steinberg::tresult PLUGIN_API getState (Steinberg::IBStream * state) SMTG_OVERRIDE;

private:
	void applyParameterChanges (Steinberg::Vst::IParameterChanges * changes);
	int effectiveMode () const;
	void rebuild ();
	template <class S> void run (Steinberg::Vst::ProcessData & data);

	static constexpr int kBlock = 1024;                  // frames per internal block
	double plain_[kNumParams];                           // parameter values from the host (plain units)
	double cur_[kNumParams];                             // values in force: a preset's values where it sets one, else plain_
	Preset ovr_;                                         // preset currently in force (empty = none)
	PresetWatcher watcher_;                              // follows StereoUpmixer_presets\active_preset.txt
	unsigned presetSeen_ = 0;
	void refreshCur ();
	void pollPresets ();
	stereo_upmixer::core core_;
	double sampleRate_ = 48000.0;
	int outChannels_ = 8;
	int inChannels_ = 2;
	// Surround pass-through: when the input bus carries 5.1/7.1 the plug-in watches channels 3.. and passes real surround content through
	// (delayed by the upmixer's latency so both paths line up); it upmixes L/R only while those channels are silent.
	std::vector<double> ring_[8];
	int ringLen_ = 0, ringPos_ = 0;
	double gain_ = 0.0;                                  // 0 = upmix, 1 = pass-through (cross-faded)
	long long hold_ = 0;                                 // samples left before falling back to upmix
	bool native_ = false;
	void resetPassthrough ();
	bool dirty_ = true;
	std::vector<double> in_, out_;                       // interleaved scratch, allocated in setupProcessing
};

} // namespace stereo_upmixer_vst
