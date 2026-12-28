// SPDX-License-Identifier: GPL-3.0-or-later
// The video decoder of the Mac for every app: a Codec 2 service, as Android expects it from the maker of a device.
// It always registers, because Android waits for it. Without a decoder that has passed its test, its list is empty and
// Android decodes with the processor as before
#define LOG_TAG "own-video"
#include <atomic>
#include <grp.h>
#include <unistd.h>
#include <android/binder_interface_utils.h>
#include <android/binder_manager.h>
#include <android/binder_process.h>
#include <utils/Log.h>
#include <C2Config.h>
#include "service.h"
#include "own-video.h"

// Part of Android's libcodec2_aidl, which speaks to the players. Its own fields are not known here, so there is ample room for them
namespace aidl::android::hardware::media::c2::utils {
struct ComponentStore : ::ndk::ICInterface {
	explicit ComponentStore(const std::shared_ptr<C2ComponentStore> &);
	::ndk::SpAIBinder asBinder() override;
	bool isRemote() override;
	uint64_t room[1024];
};
}

namespace {
constexpr uid_t CODECS = 1046;	// mediacodec
constexpr gid_t GROUPS[] = {1031, 1006, 1003};	// mediadrm, camera and graphics, as the services of other makers

class Store : public C2ComponentStore {
	struct Interface : C2InterfaceHelper {
		std::shared_ptr<C2StoreIonUsageInfo> ion;
		std::shared_ptr<C2StoreDmaBufUsageInfo> memory;
		explicit Interface(const std::shared_ptr<C2ReflectorHelper> &h) : C2InterfaceHelper(h) {
			setDerivedInstance(this);
			addParameter(DefineParam(ion, "ion-usage").withDefault(new C2StoreIonUsageInfo())
				.withFields({C2F(ion, usage).flags({C2MemoryUsage::CPU_READ | C2MemoryUsage::CPU_WRITE}), C2F(ion, capacity).inRange(0, UINT32_MAX, 1024),
					C2F(ion, heapMask).any(), C2F(ion, allocFlags).flags({}), C2F(ion, minAlignment).equalTo(0)})
				.withSetter(+[](bool, C2P<C2StoreIonUsageInfo> &me) { me.set().heapMask = ~0; me.set().allocFlags = 0; me.set().minAlignment = 0; return C2R::Ok(); }).build());
			addParameter(DefineParam(memory, "dmabuf-usage").withDefault(C2StoreDmaBufUsageInfo::AllocShared(128))
				.withFields({C2F(memory, m.usage).flags({C2MemoryUsage::CPU_READ | C2MemoryUsage::CPU_WRITE}), C2F(memory, m.capacity).inRange(0, UINT32_MAX, 1024),
					C2F(memory, m.allocFlags).flags({}), C2F(memory, m.heapName).any()})
				.withSetter(+[](bool, C2P<C2StoreDmaBufUsageInfo> &me) { strncpy(me.set().m.heapName, "system", me.v.flexCount()); me.set().m.allocFlags = 0; return C2R::Ok(); }).build());
		}
	};
	const std::shared_ptr<C2ReflectorHelper> helper = std::make_shared<C2ReflectorHelper>();
	Interface about{helper};
	const bool works;
	std::atomic<c2_node_id_t> count{1};
	const Kind *find(const C2String &name) const {
		if (works) for (const Kind &k : kinds) if (name == k.name) return &k;
		return nullptr;
	}

public:
	explicit Store(bool w) : works(w) {}
	C2String getName() const override { return "default"; }
	c2_status_t createComponent(C2String name, std::shared_ptr<C2Component> *const to) override {
		const Kind *k = find(name);
		*to = k ? make_component(*k, count++, helper) : nullptr;
		return k ? C2_OK : C2_NOT_FOUND;
	}
	c2_status_t createInterface(C2String name, std::shared_ptr<C2ComponentInterface> *const to) override {
		const Kind *k = find(name);
		*to = k ? make_interface(*k, count++, helper) : nullptr;
		return k ? C2_OK : C2_NOT_FOUND;
	}
	std::vector<std::shared_ptr<const C2Component::Traits>> listComponents() override {
		std::vector<std::shared_ptr<const C2Component::Traits>> all;
		if (works) for (const Kind &k : kinds) {
			auto t = std::make_shared<C2Component::Traits>();
			t->name = k.name; t->mediaType = k.type; t->owner = "default";
			t->domain = C2Component::DOMAIN_VIDEO; t->kind = C2Component::KIND_DECODER;
			t->rank = 0x100;	// Before those of the processor, which have 0x200
			all.push_back(t);
		}
		return all;
	}
	c2_status_t copyBuffer(std::shared_ptr<C2GraphicBuffer>, std::shared_ptr<C2GraphicBuffer>) override { return C2_OMITTED; }
	c2_status_t query_sm(const std::vector<C2Param *> &on, const std::vector<C2Param::Index> &which, std::vector<std::unique_ptr<C2Param>> *const to) const override { return about.query(on, which, C2_MAY_BLOCK, to); }
	c2_status_t config_sm(const std::vector<C2Param *> &p, std::vector<std::unique_ptr<C2SettingResult>> *const bad) override { return about.config(p, C2_MAY_BLOCK, bad); }
	std::shared_ptr<C2ParamReflector> getParamReflector() const override { return helper; }
	c2_status_t querySupportedParams_nb(std::vector<std::shared_ptr<C2ParamDescriptor>> *const p) const override { return about.querySupportedParams(p); }
	c2_status_t querySupportedValues_sm(std::vector<C2FieldSupportedValuesQuery> &f) const override { return about.querySupportedValues(f, C2_MAY_BLOCK); }
};
}

int main(int count, char **words) {
	// The mark of the test that the decoder passed on this Mac with these drivers
	const char *mark = count > 1 ? words[1] : "/metadata/own-chips/video.good";
	const bool works = access(mark, F_OK) == 0 && own_video_share(CODECS);
	// Video comes from strangers: whatever reads it may do no more than it has to
	if (setgroups(sizeof GROUPS / sizeof *GROUPS, GROUPS) || setgid(CODECS) || setuid(CODECS)) { ALOGE("cannot step down"); return 1; }
	ABinderProcess_setThreadPoolMaxThreadCount(8);
	ABinderProcess_startThreadPool();
	auto store = ndk::SharedRefBase::make<aidl::android::hardware::media::c2::utils::ComponentStore>(std::make_shared<Store>(works));
	const auto e = AServiceManager_addService(store->asBinder().get(), "android.hardware.media.c2.IComponentStore/default");
	if (e != EX_NONE) { ALOGE("cannot register: %d", e); return 1; }
	ALOGI("ready, %s", works ? "with the decoder of the Mac" : "no decoder yet");
	ABinderProcess_joinThreadPool();
	return 1;
}
