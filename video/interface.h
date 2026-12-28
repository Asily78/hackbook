// SPDX-License-Identifier: GPL-3.0-or-later
// What a player can ask our decoders, and tell them
#pragma once
#include <SimpleC2Interface.h>
#include "service.h"

class Interface : public android::SimpleInterface<void>::BaseParams {
public:
	Interface(const Kind &, const std::shared_ptr<C2ReflectorHelper> &);
	uint32_t delay() const { return mActualOutputDelay->value; }
	std::shared_ptr<C2StreamColorAspectsInfo::output> color() { auto l = lock(); return shown; }

private:
	std::shared_ptr<C2StreamProfileLevelInfo::input> level;
	std::shared_ptr<C2StreamPictureSizeInfo::output> size;
	std::shared_ptr<C2StreamMaxPictureSizeTuning::output> largest;
	std::shared_ptr<C2StreamMaxBufferSizeInfo::input> piece;
	std::shared_ptr<C2StreamColorInfo::output> format;
	std::shared_ptr<C2StreamPixelFormatInfo::output> pixels;
	std::shared_ptr<C2StreamColorAspectsTuning::output> usual;	// From the file around the video
	std::shared_ptr<C2StreamColorAspectsInfo::input> coded;	// From the video itself
	std::shared_ptr<C2StreamColorAspectsInfo::output> shown;
};
