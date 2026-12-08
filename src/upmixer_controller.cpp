#include "upmixer_controller.h"
#include "upmixer_params.h"
#include "upmixer_ids.h"
#include "upmixer_editor.h"
#include "upmixer_log.h"
#include "base/source/fstreamer.h"
#include "pluginterfaces/base/ustring.h"
#include "public.sdk/source/vst/vstparameters.h"

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace stereo_upmixer_vst {

// A stepped parameter: plain value = lo + step * n. (RangeParameter treats plain values as step indices, which does not fit 0.5 dB / 5 Hz steps.)
class SteppedParameter : public Parameter {
public:
	SteppedParameter (int id)
	: Parameter (UString128 (param_def (id).name), (ParamID)id, UString128 (param_def (id).units),
	             norm_from_plain (id, param_def (id).def), param_steps (id), ParameterInfo::kCanAutomate), id_ (id) {}

	ParamValue toPlain (ParamValue norm) const SMTG_OVERRIDE { return plain_from_norm (id_, norm); }
	ParamValue toNormalized (ParamValue plain) const SMTG_OVERRIDE { return norm_from_plain (id_, plain); }
	void toString (ParamValue norm, String128 string) const SMTG_OVERRIDE {
		const ParamDef & d = param_def (id_);
		UString wrapper (string, str16BufferSize (String128));
		wrapper.printFloat (plain_from_norm (id_, norm), d.step < 1.0 ? 1 : 0);
	}
	bool fromString (const TChar * string, ParamValue & norm) const SMTG_OVERRIDE {
		UString wrapper (const_cast<TChar *> (string), strlen16 (string));
		double plain;
		if (!wrapper.scanFloat (plain)) return false;
		norm = norm_from_plain (id_, plain);
		return true;
	}
private:
	int id_;
};

tresult PLUGIN_API UpmixerController::initialize (FUnknown * context) {
	DIAG ("controller initialize");
	tresult r = EditController::initialize (context);
	if (r != kResultOk) return r;

	for (int id = 0; id < kNumParams; ++id) {
		const ParamDef & d = param_def (id);
		UString128 title (d.name);
		if (id == kMode) {
			auto * p = new StringListParameter (title, (ParamID)id, nullptr, ParameterInfo::kCanAutomate | ParameterInfo::kIsList);
			p->appendString (STR16 ("Auto"));
			p->appendString (STR16 ("2.1"));
			p->appendString (STR16 ("5.1"));
			p->appendString (STR16 ("7.1"));
			p->setNormalized (norm_from_plain (id, d.def));
			parameters.addParameter (p);
		} else if (id == kHighpass) {
			parameters.addParameter (title, nullptr, 1, norm_from_plain (id, d.def), ParameterInfo::kCanAutomate, (ParamID)id);
		} else {
			parameters.addParameter (new SteppedParameter (id));
		}
	}
	return kResultOk;
}

IPlugView * PLUGIN_API UpmixerController::createView (FIDString name) {
	if (name && FIDStringsEqual (name, ViewType::kEditor)) return new UpmixerEditor (this);
	return nullptr;
}

tresult PLUGIN_API UpmixerController::setComponentState (IBStream * state) {
	if (!state) return kResultFalse;
	IBStreamer s (state, kLittleEndian);
	int32 version = 0;
	if (!s.readInt32 (version) || version < 1) return kResultFalse;
	for (int i = 0; i < kNumParams; ++i) {
		double n;
		if (!s.readDouble (n)) break;
		setParamNormalized ((ParamID)i, n);
	}
	return kResultOk;
}

} // namespace stereo_upmixer_vst
