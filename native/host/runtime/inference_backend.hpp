#pragma once
// Keep preprocessing, postprocessing and task checkpoints shared. Only the
// inference SDK differs in the isolated Windows 7 build.
#ifdef OKWW_WINDOWS7
#include "inference_win7.hpp"
namespace okww { namespace inference = legacy_inference; }
#else
#include <openvino/openvino.hpp>
namespace okww { namespace inference = ov; }
#endif
