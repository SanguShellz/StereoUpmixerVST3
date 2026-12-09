#include "upmixer_processor.h"
#include "upmixer_ids.h"
#include "upmixer_log.h"
#include "public.sdk/source/vst/vstaudioprocessoralgo.h"
#include "base/source/fstreamer.h"
#include "pluginterfaces/base/ustring.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "pluginterfaces/vst/vstspeaker.h"
#include <algorithm>
#include <cmath>

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace stereo_upmixer_vst {

UpmixerProcessor::UpmixerProcessor () {
	DIAG ("processor created");
	setControllerClass (kControllerUID);
	for (int i = 0; i < kNumParams; ++i) plain_[i] = cur_[i] = param_def (i).def;
}

void UpmixerProcessor::refreshCur () {
	for (int i = 0; i < kNumParams; ++i) cur_[i] = ovr_.has[i] ? ovr_.v[i] : plain_[i];
}

void UpmixerProcessor::pollPresets () {
	if (watcher_.version () == presetSeen_) return;
	Preset p; unsigned v = 0;
	if (!watcher_.fetch (p, v)) return;                      // watcher thread is publishing right now: try again next block
	ovr_ = p; presetSeen_ = v;
	refreshCur ();
	dirty_ = true;
}

tresult PLUGIN_API UpmixerProcessor::terminate () {
	watcher_.stop ();
	return AudioEffect::terminate ();
}

tresult PLUGIN_API UpmixerProcessor::initialize (FUnknown * context) {
	tresult r = AudioEffect::initialize (context);
	if (r != kResultOk) return r;
	addAudioInput (STR16 ("Stereo In"), SpeakerArr::kStereo);
	addAudioOutput (STR16 ("Surround Out"), SpeakerArr::k71Music);
	return kResultOk;
}

// Accept stereo in; 7.1 (L R C LFE Ls Rs Sl Sr) or any 6-channel layout that starts L R C LFE (5.1) out.
static bool acceptedOutput (SpeakerArrangement a) {
	if (a == SpeakerArr::k71Music) return true;
	const SpeakerArrangement front = kSpeakerL | kSpeakerR | kSpeakerC | kSpeakerLfe;
	return SpeakerArr::getChannelCount (a) == 6 && (a & front) == front;
}

tresult PLUGIN_API UpmixerProcessor::setBusArrangements (SpeakerArrangement * inputs, int32 numIns,
                                                         SpeakerArrangement * outputs, int32 numOuts) {
	DIAG ("setBusArrangements ins=%d outs=%d in0=0x%llx out0=0x%llx", (int)numIns, (int)numOuts, numIns > 0 ? (unsigned long long)inputs[0] : 0ull, numOuts > 0 ? (unsigned long long)outputs[0] : 0ull);
	if (numIns != 1 || numOuts != 1) return kResultFalse;
	if ((inputs[0] != SpeakerArr::kStereo && inputs[0] != SpeakerArr::k71Music) || !acceptedOutput (outputs[0])) return kResultFalse;
	getAudioInput (0)->setArrangement (inputs[0]);
	getAudioOutput (0)->setArrangement (outputs[0]);
	outChannels_ = SpeakerArr::getChannelCount (outputs[0]);
	inChannels_ = SpeakerArr::getChannelCount (inputs[0]);
	dirty_ = true;
	return kResultTrue;
}

tresult PLUGIN_API UpmixerProcessor::canProcessSampleSize (int32 symbolicSampleSize) {
	return (symbolicSampleSize == kSample32 || symbolicSampleSize == kSample64) ? kResultTrue : kResultFalse;
}

tresult PLUGIN_API UpmixerProcessor::setupProcessing (ProcessSetup & newSetup) {
	DIAG ("setupProcessing rate=%.0f maxBlock=%d sampleSize=%d", newSetup.sampleRate, (int)newSetup.maxSamplesPerBlock, (int)newSetup.symbolicSampleSize);
	sampleRate_ = newSetup.sampleRate;
	in_.assign ((size_t)kBlock * 2, 0.0);
	out_.assign ((size_t)kBlock * 8, 0.0);
	if (auto * bus = getAudioOutput (0)) outChannels_ = SpeakerArr::getChannelCount (bus->getArrangement ());
	dirty_ = true;
	rebuild ();
	return AudioEffect::setupProcessing (newSetup);
}

void UpmixerProcessor::resetPassthrough () {
	ringLen_ = (int)getLatencySamples ();
	ringPos_ = 0;
	for (auto & r : ring_) r.assign ((size_t)std::max (1, ringLen_), 0.0);
	gain_ = 0.0; hold_ = 0; native_ = false;
}

tresult PLUGIN_API UpmixerProcessor::setActive (TBool state) {
	DIAG ("setActive %d (outChannels=%d)", (int)state, outChannels_);
	if (state) { watcher_.start (); dirty_ = true; rebuild (); core_.reset (); resetPassthrough (); }
	else watcher_.stop ();
	return AudioEffect::setActive (state);
}

int UpmixerProcessor::effectiveMode () const {
	const int sel = (int)std::lround (cur_[kMode]);          // 0 Auto, 1 = 2.1, 2 = 5.1, 3 = 7.1
	int mode = sel == 1 ? 0 : (sel == 2 ? 1 : (sel == 3 ? 2 : (outChannels_ >= 8 ? 2 : 1)));
	if (mode == 2 && outChannels_ < 8) mode = 1;               // a 5.1 bus cannot carry the side channels
	return mode;
}

void UpmixerProcessor::rebuild () {
	refreshCur ();
	stereo_upmixer::params p;
	p.frontDb = (float)cur_[kFront]; p.centerDb = (float)cur_[kCenter]; p.sideDb = (float)cur_[kSide];
	p.rearDb = (float)cur_[kRear]; p.lfeDb = (float)cur_[kLfe];
	p.crossHz = (float)cur_[kCrossover]; p.focus = (float)cur_[kFocus]; p.surroundAmt = (float)cur_[kAmount];
	p.centerFocus = (float)cur_[kCenterFocus]; p.lowCutHz = (float)cur_[kLowCut]; p.highCutHz = (float)cur_[kHighCut];
	p.rearShare = (float)cur_[kRearShare]; p.rearDelayMs = (float)cur_[kRearDelay];
	p.separation = (float)cur_[kSeparation]; p.bassFeed = (float)cur_[kBassFeed];
	p.highpass = cur_[kHighpass] > 0.5;
	p.mode = effectiveMode ();
	p.pad51 = (p.mode == 0);                                   // 2.1 is carried in a 6-channel frame: FL FR - LFE - -
	core_.update (p, sampleRate_);
	dirty_ = false;
	if ((int)getLatencySamples () != ringLen_) { const double g = gain_; const long long h = hold_; resetPassthrough (); gain_ = g; hold_ = h; }
}

uint32 PLUGIN_API UpmixerProcessor::getLatencySamples () {
	return effectiveMode () == 0 ? 0u : (uint32)stereo_upmixer::N;
}

void UpmixerProcessor::applyParameterChanges (IParameterChanges * changes) {
	if (!changes) return;
	const int32 n = changes->getParameterCount ();
	for (int32 i = 0; i < n; ++i) {
		IParamValueQueue * q = changes->getParameterData (i);
		if (!q) continue;
		const ParamID id = q->getParameterId ();
		if (id >= (ParamID)kNumParams) continue;
		const int32 points = q->getPointCount ();
		if (points <= 0) continue;
		int32 offset; ParamValue value;
		if (q->getPoint (points - 1, offset, value) == kResultTrue) {   // last point wins; parameters are not smoothed per sample
			plain_[id] = plain_from_norm ((int)id, value);
			dirty_ = true;
		}
	}
	if (dirty_) refreshCur ();
}

template <class S> void UpmixerProcessor::run (ProcessData & data) {
	AudioBusBuffers & inBus = data.inputs[0];
	AudioBusBuffers & outBus = data.outputs[0];
	S ** in = (S **)getChannelBuffersPointer (processSetup, inBus);
	S ** out = (S **)getChannelBuffersPointer (processSetup, outBus);
	const int inCh = inBus.numChannels, outCh = outBus.numChannels;
	const int cc = core_.out_channels ();
	const int total = data.numSamples;
	const bool adaptive = inCh > 2;                          // surround-capable input bus: watch the extra channels
	const int nc = std::min (inCh, 8);
	const double step = 1.0 / std::max (16.0, 0.005 * sampleRate_);       // ~5 ms cross-fade
	const long long holdMax = (long long)(1.0 * sampleRate_);            // stay in pass-through for 1 s after the last surround signal
	const double thr = 1e-5;                                              // about -100 dBFS

	for (int off = 0; off < total; off += kBlock) {
		const int m = std::min (kBlock, total - off);
		if (adaptive) {
			double peak = 0.0;
			for (int c = 2; c < inCh; ++c)
				for (int i = 0; i < m; ++i) { const double v = std::fabs ((double)in[c][off + i]); if (v > peak) peak = v; }
			if (peak > thr) hold_ = holdMax; else hold_ = std::max (0ll, hold_ - m);
			const bool nat = hold_ > 0;
			if (nat != native_) { native_ = nat; DIAG ("surround content %s -> %s", nat ? "detected" : "gone", nat ? "passing through" : "upmixing L/R"); }
		}
		for (int i = 0; i < m; ++i) {
			in_[2 * i] = in[0][off + i];
			in_[2 * i + 1] = inCh > 1 ? in[1][off + i] : in[0][off + i];
		}
		core_.process (in_.data (), (size_t)m, out_.data ());
		const double target = (adaptive && hold_ > 0) ? 1.0 : 0.0;
		for (int i = 0; i < m; ++i) {
			double dl[8] = {0, 0, 0, 0, 0, 0, 0, 0};
			if (adaptive) {
				for (int c = 0; c < nc; ++c) {
					const double x = (double)in[c][off + i];
					if (ringLen_ > 0) { double & slot = ring_[c][(size_t)ringPos_]; dl[c] = slot; slot = x; } else dl[c] = x;
				}
				if (ringLen_ > 0 && ++ringPos_ >= ringLen_) ringPos_ = 0;
			}
			if (gain_ < target) gain_ = std::min (target, gain_ + step);
			else if (gain_ > target) gain_ = std::max (target, gain_ - step);
			for (int c = 0; c < outCh; ++c) {
				const double up = c < cc ? out_[(size_t)cc * i + c] : 0.0;
				const double pt = c < nc ? dl[c] : 0.0;
				out[c][off + i] = (S)(up * (1.0 - gain_) + pt * gain_);
			}
		}
	}
	outBus.silenceFlags = 0;
}

tresult PLUGIN_API UpmixerProcessor::process (ProcessData & data) {
#ifdef UPMIXER_DIAG
	static unsigned long long calls = 0;
	++calls;
	const bool logIt = calls <= 3 || calls % 20000 == 0;
	if (logIt) {
		double inPeak = 0, outPeak = 0;
		if (data.numInputs > 0 && data.numSamples > 0 && data.inputs[0].numChannels > 0 && data.symbolicSampleSize == kSample32 && data.inputs[0].channelBuffers32)
			for (int i = 0; i < data.numSamples; ++i) { double v = std::fabs ((double)data.inputs[0].channelBuffers32[0][i]); if (v > inPeak) inPeak = v; }
		DIAG ("process #%llu inputs=%d outputs=%d inCh=%d outCh=%d samples=%d size=%d inPeakCh0=%.4f outChannels_=%d mode=%d",
		      calls, (int)data.numInputs, (int)data.numOutputs, data.numInputs > 0 ? (int)data.inputs[0].numChannels : -1,
		      data.numOutputs > 0 ? (int)data.outputs[0].numChannels : -1, (int)data.numSamples, (int)data.symbolicSampleSize, inPeak, outChannels_, effectiveMode ());
		(void)outPeak;
	}
#endif
	pollPresets ();
	applyParameterChanges (data.inputParameterChanges);
	if (data.numInputs < 1 || data.numOutputs < 1 || data.numSamples <= 0) return kResultOk;
	if (data.outputs[0].numChannels != outChannels_) { outChannels_ = data.outputs[0].numChannels; dirty_ = true; }
	if (data.inputs[0].numChannels < 1 || data.outputs[0].numChannels < 1) return kResultOk;
	if (dirty_) rebuild ();
	if (data.symbolicSampleSize == kSample32) run<Sample32> (data); else run<Sample64> (data);
	return kResultOk;
}

tresult PLUGIN_API UpmixerProcessor::getState (IBStream * state) {
	IBStreamer s (state, kLittleEndian);
	s.writeInt32 (kStateVersion);
	for (int i = 0; i < kNumParams; ++i) s.writeDouble (norm_from_plain (i, plain_[i]));
	return kResultOk;
}

tresult PLUGIN_API UpmixerProcessor::setState (IBStream * state) {
	IBStreamer s (state, kLittleEndian);
	int32 version = 0;
	if (!s.readInt32 (version) || version < 1) return kResultFalse;
	for (int i = 0; i < kNumParams; ++i) {
		double n;
		if (!s.readDouble (n)) break;                          // older/shorter state: keep the defaults for the rest
		plain_[i] = plain_from_norm (i, n);
	}
	refreshCur ();
	dirty_ = true;
	return kResultOk;
}

} // namespace stereo_upmixer_vst
