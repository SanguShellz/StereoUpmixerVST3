#include "upmixer_processor.h"
#include "upmixer_controller.h"
#include "upmixer_ids.h"
#include "upmixer_log.h"
#include "public.sdk/source/main/pluginfactory.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"

using namespace Steinberg;
using namespace Steinberg::Vst;
using namespace stereo_upmixer_vst;

namespace { struct DiagLoaded { DiagLoaded () { DIAG ("DLL loaded (UpmixerVST3 diagnostic build)"); } ~DiagLoaded () { DIAG ("DLL unloaded"); } } gDiagLoaded; }

BEGIN_FACTORY_DEF (STEREO_UPMIXER_VENDOR, "", "")

	DEF_CLASS2 (INLINE_UID_FROM_FUID (kProcessorUID),
	            PClassInfo::kManyInstances,
	            kVstAudioEffectClass,
	            STEREO_UPMIXER_NAME,
	            Vst::kDistributable,
	            PlugType::kFxSurround,
	            STEREO_UPMIXER_VERSION,
	            kVstVersionString,
	            UpmixerProcessor::createInstance)

	DEF_CLASS2 (INLINE_UID_FROM_FUID (kControllerUID),
	            PClassInfo::kManyInstances,
	            kVstComponentControllerClass,
	            STEREO_UPMIXER_NAME " Controller",
	            0,
	            "",
	            STEREO_UPMIXER_VERSION,
	            kVstVersionString,
	            UpmixerController::createInstance)

END_FACTORY
