// SPDX-License-Identifier: GPL-3.0-or-later
#include "interface.h"
#include <hardware/gralloc.h>

const Kind kinds[3] = {
	{"c2.own.avc.decoder", "video/avc", 0},
	{"c2.own.vp9.decoder", "video/x-vnd.on2.vp9", 1},
	{"c2.own.av1.decoder", "video/av01", 2},
};

namespace {
using std::vector;
template <typename T> using P = C2InterfaceHelper::C2P<T>;

C2R set_size(bool, const P<C2StreamPictureSizeInfo::output> &old, P<C2StreamPictureSizeInfo::output> &me) {
	C2R r = C2R::Ok();
	if (!me.F(me.v.width).supportsAtAll(me.v.width)) { r = r.plus(C2SettingResultBuilder::BadValue(me.F(me.v.width))); me.set().width = old.v.width; }
	if (!me.F(me.v.height).supportsAtAll(me.v.height)) { r = r.plus(C2SettingResultBuilder::BadValue(me.F(me.v.height))); me.set().height = old.v.height; }
	return r;
}
C2R set_largest(bool, P<C2StreamMaxPictureSizeTuning::output> &me, const P<C2StreamPictureSizeInfo::output> &size) {
	me.set().width = std::min(std::max(me.v.width, size.v.width), LARGEST);
	me.set().height = std::min(std::max(me.v.height, size.v.height), LARGEST);
	return C2R::Ok();
}
C2R set_piece(bool, P<C2StreamMaxBufferSizeInfo::input> &me, const P<C2StreamMaxPictureSizeTuning::output> &largest) {
	// Half of the picture, and never less than a full key frame of a film needs
	me.set().value = std::max((largest.v.width + 63) / 64 * ((largest.v.height + 63) / 64) * 3072, 2u << 20);
	return C2R::Ok();
}
C2R set_level(bool, P<C2StreamProfileLevelInfo::input> &, const P<C2StreamPictureSizeInfo::output> &) { return C2R::Ok(); }
template <typename T> C2R set_color(bool, P<T> &me) {
	if (me.v.range > C2Color::RANGE_OTHER) me.set().range = C2Color::RANGE_OTHER;
	if (me.v.primaries > C2Color::PRIMARIES_OTHER) me.set().primaries = C2Color::PRIMARIES_OTHER;
	if (me.v.transfer > C2Color::TRANSFER_OTHER) me.set().transfer = C2Color::TRANSFER_OTHER;
	if (me.v.matrix > C2Color::MATRIX_OTHER) me.set().matrix = C2Color::MATRIX_OTHER;
	return C2R::Ok();
}
C2R set_shown(bool, P<C2StreamColorAspectsInfo::output> &me, const P<C2StreamColorAspectsTuning::output> &usual, const P<C2StreamColorAspectsInfo::input> &coded) {
	me.set().range = coded.v.range ? coded.v.range : usual.v.range;
	me.set().primaries = coded.v.primaries ? coded.v.primaries : usual.v.primaries;
	me.set().transfer = coded.v.transfer ? coded.v.transfer : usual.v.transfer;
	me.set().matrix = coded.v.matrix ? coded.v.matrix : usual.v.matrix;
	return C2R::Ok();
}

struct Levels { C2Config::profile_t profile; C2Config::level_t level; vector<uint32_t> profiles, levels; };
struct Known : C2Config { static Levels levels(uint32_t codec) {
	switch (codec) {
	case 0: return {PROFILE_AVC_HIGH, LEVEL_AVC_5_1, {PROFILE_AVC_CONSTRAINED_BASELINE, PROFILE_AVC_BASELINE, PROFILE_AVC_MAIN, PROFILE_AVC_CONSTRAINED_HIGH, PROFILE_AVC_PROGRESSIVE_HIGH, PROFILE_AVC_HIGH},
		{LEVEL_AVC_1, LEVEL_AVC_1B, LEVEL_AVC_1_1, LEVEL_AVC_1_2, LEVEL_AVC_1_3, LEVEL_AVC_2, LEVEL_AVC_2_1, LEVEL_AVC_2_2, LEVEL_AVC_3, LEVEL_AVC_3_1, LEVEL_AVC_3_2, LEVEL_AVC_4, LEVEL_AVC_4_1, LEVEL_AVC_4_2, LEVEL_AVC_5, LEVEL_AVC_5_1}};
	case 1: return {PROFILE_VP9_0, LEVEL_VP9_5_1, {PROFILE_VP9_0},
		{LEVEL_VP9_1, LEVEL_VP9_1_1, LEVEL_VP9_2, LEVEL_VP9_2_1, LEVEL_VP9_3, LEVEL_VP9_3_1, LEVEL_VP9_4, LEVEL_VP9_4_1, LEVEL_VP9_5, LEVEL_VP9_5_1}};
	default: return {PROFILE_AV1_0, LEVEL_AV1_5_1, {PROFILE_AV1_0},
		{LEVEL_AV1_2, LEVEL_AV1_2_1, LEVEL_AV1_2_2, LEVEL_AV1_2_3, LEVEL_AV1_3, LEVEL_AV1_3_1, LEVEL_AV1_3_2, LEVEL_AV1_3_3, LEVEL_AV1_4, LEVEL_AV1_4_1, LEVEL_AV1_4_2, LEVEL_AV1_4_3, LEVEL_AV1_5, LEVEL_AV1_5_1}};
	}
} };
}

Interface::Interface(const Kind &k, const std::shared_ptr<C2ReflectorHelper> &helper)
	: BaseParams(helper, k.name, C2Component::KIND_DECODER, C2Component::DOMAIN_VIDEO, k.type) {
	noPrivateBuffers();
	noInputReferences();
	noOutputReferences();
	noInputLatency();
	noTimeStretch();
	if (k.codec == 0) {	// Pictures come in another order than they are shown in
		addParameter(DefineParam(mActualOutputDelay, C2_PARAMKEY_OUTPUT_DELAY)
			.withDefault(new C2PortActualDelayTuning::output(8))
			.withFields({C2F(mActualOutputDelay, value).inRange(0, 16)})
			.withSetter(android::Setter<C2PortActualDelayTuning::output>::StrictValueWithNoDeps).build());
	} else {
		noOutputLatency();
	}
	addParameter(DefineParam(mAttrib, C2_PARAMKEY_COMPONENT_ATTRIBUTES)
		.withConstValue(new C2ComponentAttributesSetting(C2Component::ATTRIB_IS_TEMPORAL)).build());
	addParameter(DefineParam(size, C2_PARAMKEY_PICTURE_SIZE)
		.withDefault(new C2StreamPictureSizeInfo::output(0u, 320, 240))
		.withFields({C2F(size, width).inRange(2, LARGEST), C2F(size, height).inRange(2, LARGEST)})
		.withSetter(set_size).build());
	Levels l = Known::levels(k.codec);
	addParameter(DefineParam(level, C2_PARAMKEY_PROFILE_LEVEL)
		.withDefault(new C2StreamProfileLevelInfo::input(0u, l.profile, l.level))
		.withFields({C2F(level, profile).oneOf(l.profiles), C2F(level, level).oneOf(l.levels)})
		.withSetter(set_level, size).build());
	addParameter(DefineParam(largest, C2_PARAMKEY_MAX_PICTURE_SIZE)
		.withDefault(new C2StreamMaxPictureSizeTuning::output(0u, 320, 240))
		.withFields({C2F(size, width).inRange(2, LARGEST, 2), C2F(size, height).inRange(2, LARGEST, 2)})
		.withSetter(set_largest, size).build());
	addParameter(DefineParam(piece, C2_PARAMKEY_INPUT_MAX_BUFFER_SIZE)
		.withDefault(new C2StreamMaxBufferSizeInfo::input(0u, 2u << 20))
		.withFields({C2F(piece, value).any()})
		.calculatedAs(set_piece, largest).build());
	helper->addStructDescriptors<C2ChromaOffsetStruct>();
	format = C2StreamColorInfo::output::AllocShared({C2ChromaOffsetStruct::ITU_YUV_420_0()}, 0u, 8u, C2Color::YUV_420);
	addParameter(DefineParam(format, C2_PARAMKEY_CODED_COLOR_INFO).withConstValue(format).build());
	auto any = [](auto &p) { return vector<C2ParamFieldValues>{
		C2F(p, range).inRange(C2Color::RANGE_UNSPECIFIED, C2Color::RANGE_OTHER), C2F(p, primaries).inRange(C2Color::PRIMARIES_UNSPECIFIED, C2Color::PRIMARIES_OTHER),
		C2F(p, transfer).inRange(C2Color::TRANSFER_UNSPECIFIED, C2Color::TRANSFER_OTHER), C2F(p, matrix).inRange(C2Color::MATRIX_UNSPECIFIED, C2Color::MATRIX_OTHER)}; };
	addParameter(DefineParam(usual, C2_PARAMKEY_DEFAULT_COLOR_ASPECTS)
		.withDefault(new C2StreamColorAspectsTuning::output(0u, C2Color::RANGE_UNSPECIFIED, C2Color::PRIMARIES_UNSPECIFIED, C2Color::TRANSFER_UNSPECIFIED, C2Color::MATRIX_UNSPECIFIED))
		.withFields(any(usual)).withSetter(set_color<C2StreamColorAspectsTuning::output>).build());
	addParameter(DefineParam(coded, C2_PARAMKEY_VUI_COLOR_ASPECTS)
		.withDefault(new C2StreamColorAspectsInfo::input(0u, C2Color::RANGE_LIMITED, C2Color::PRIMARIES_UNSPECIFIED, C2Color::TRANSFER_UNSPECIFIED, C2Color::MATRIX_UNSPECIFIED))
		.withFields(any(coded)).withSetter(set_color<C2StreamColorAspectsInfo::input>).build());
	addParameter(DefineParam(shown, C2_PARAMKEY_COLOR_ASPECTS)
		.withDefault(new C2StreamColorAspectsInfo::output(0u, C2Color::RANGE_UNSPECIFIED, C2Color::PRIMARIES_UNSPECIFIED, C2Color::TRANSFER_UNSPECIFIED, C2Color::MATRIX_UNSPECIFIED))
		.withFields(any(shown)).withSetter(set_shown, usual, coded).build());
	addParameter(DefineParam(pixels, C2_PARAMKEY_PIXEL_FORMAT)
		.withDefault(new C2StreamPixelFormatInfo::output(0u, HAL_PIXEL_FORMAT_YCBCR_420_888))
		.withFields({C2F(pixels, value).oneOf({HAL_PIXEL_FORMAT_YCBCR_420_888, HAL_PIXEL_FORMAT_IMPLEMENTATION_DEFINED})})
		.withSetter(android::Setter<C2StreamPixelFormatInfo::output>::StrictValueWithNoDeps).build());
}

std::shared_ptr<C2ComponentInterface> make_interface(const Kind &k, c2_node_id_t id, const std::shared_ptr<C2ReflectorHelper> &helper) {
	return std::make_shared<android::SimpleInterface<Interface>>(k.name, id, std::make_shared<Interface>(k, helper));
}
