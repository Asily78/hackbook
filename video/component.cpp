// SPDX-License-Identifier: GPL-3.0-or-later
// One video that is being decoded. The player hands over pieces of it ("work"), a thread of our own gives them to the chip
// and hands back the pictures in the order in which they are shown
#define LOG_TAG "own-video"
#include <condition_variable>
#include <map>
#include <thread>
#include <hardware/gralloc.h>
#include <utils/Log.h>
#include <C2PlatformSupport.h>
#include "interface.h"
#include "own-video.h"

namespace {
using std::list, std::shared_ptr, std::unique_ptr, std::vector;
using Work = unique_ptr<C2Work>;
using Lock = std::unique_lock<std::mutex>;

// From the numbers of ISO 23001-8
struct Color : C2Color { static void read(const uint8_t c[4], C2StreamColorAspectsInfo::input &to) {
	to.range = c[0] == 1 ? RANGE_FULL : RANGE_LIMITED;
	switch (c[1]) {
	case 1: to.primaries = PRIMARIES_BT709; break;
	case 4: to.primaries = PRIMARIES_BT470_M; break;
	case 5: to.primaries = PRIMARIES_BT601_625; break;
	case 6: case 7: to.primaries = PRIMARIES_BT601_525; break;
	case 8: to.primaries = PRIMARIES_GENERIC_FILM; break;
	case 9: to.primaries = PRIMARIES_BT2020; break;
	case 11: to.primaries = PRIMARIES_RP431; break;
	case 12: to.primaries = PRIMARIES_EG432; break;
	case 22: to.primaries = PRIMARIES_EBU3213; break;
	default: to.primaries = PRIMARIES_UNSPECIFIED;
	}
	switch (c[2]) {
	case 1: case 6: case 14: case 15: to.transfer = TRANSFER_170M; break;
	case 4: to.transfer = TRANSFER_GAMMA22; break;
	case 5: to.transfer = TRANSFER_GAMMA28; break;
	case 7: to.transfer = TRANSFER_240M; break;
	case 8: to.transfer = TRANSFER_LINEAR; break;
	case 11: to.transfer = TRANSFER_XVYCC; break;
	case 12: to.transfer = TRANSFER_BT1361; break;
	case 13: to.transfer = TRANSFER_SRGB; break;
	case 16: to.transfer = TRANSFER_ST2084; break;
	case 17: to.transfer = TRANSFER_ST428; break;
	case 18: to.transfer = TRANSFER_HLG; break;
	default: to.transfer = TRANSFER_UNSPECIFIED;
	}
	switch (c[3]) {
	case 1: to.matrix = MATRIX_BT709; break;
	case 4: to.matrix = MATRIX_FCC47_73_682; break;
	case 5: case 6: to.matrix = MATRIX_BT601; break;
	case 7: to.matrix = MATRIX_240M; break;
	case 9: to.matrix = MATRIX_BT2020; break;
	case 10: to.matrix = MATRIX_BT2020_CONSTANT; break;
	default: to.matrix = MATRIX_UNSPECIFIED;
	}
} };

// 10 bits become 8: only their upper byte is taken. `step` is the distance between two values of the picture
void plane(const uint8_t *from, size_t row, uint8_t *to, const C2PlaneInfo &p, uint32_t w, uint32_t h, size_t step, size_t half) {
	for (uint32_t y = 0; y < h; y++, from += row, to += p.rowInc) {
		if (step == 1 && p.colInc == 1) memcpy(to, from, w);
		else for (uint32_t x = 0; x < w; x++) to[ptrdiff_t(x) * p.colInc] = from[x * step + half];
	}
}
bool copy(const OwnPicture &p, C2GraphicView &view) {
	const C2PlanarLayout l = view.layout();
	if (l.type != C2PlanarLayout::TYPE_YUV || l.numPlanes < 3) return false;
	const size_t wide = p.ten ? 2 : 1;
	const uint32_t w = p.width, h = p.height, cw = (w + 1) / 2, ch = (h + 1) / 2;
	// The part to show comes from the video itself, so it has to be inside the picture, and the picture inside the room for it
	if (!w || !h || w > view.width() || h > view.height()) return false;
	if ((uint64_t(p.x) + w) * wide > p.row || (uint64_t(p.x / 2) + cw) * 2 * wide > p.row) return false;
	if (uint64_t(p.y) + h > p.rows || uint64_t(p.y / 2) + ch > (uint64_t(p.rows) + 1) / 2) return false;
	const uint8_t *y = p.data + p.y * p.row + p.x * wide, *uv = p.data + p.row * p.rows + p.y / 2 * p.row + p.x / 2 * 2 * wide;
	uint8_t *const *to = view.data();
	const C2PlaneInfo &U = l.planes[C2PlanarLayout::PLANE_U], &V = l.planes[C2PlanarLayout::PLANE_V];
	uint8_t *u = to[C2PlanarLayout::PLANE_U], *v = to[C2PlanarLayout::PLANE_V];
	plane(y, p.row, to[C2PlanarLayout::PLANE_Y], l.planes[C2PlanarLayout::PLANE_Y], w, h, wide, wide - 1);
	if (!p.ten && U.colInc == 2 && V.colInc == 2 && v == u + 1 && U.rowInc == V.rowInc) {
		for (uint32_t r = 0; r < ch; r++) memcpy(u + ptrdiff_t(r) * U.rowInc, uv + r * p.row, cw * 2);
	} else if (!p.ten && U.colInc == 1 && V.colInc == 1) {
		for (uint32_t r = 0; r < ch; r++) {
			const uint8_t *__restrict from = uv + r * p.row;
			uint8_t *__restrict a = u + ptrdiff_t(r) * U.rowInc, *__restrict b = v + ptrdiff_t(r) * V.rowInc;
			for (uint32_t c = 0; c < cw; c++) { a[c] = from[2 * c]; b[c] = from[2 * c + 1]; }
		}
	} else {
		plane(uv, p.row, u, U, cw, ch, 2 * wide, wide - 1);
		plane(uv, p.row, v, V, cw, ch, 2 * wide, 2 * wide - 1);
	}
	return true;
}

class Component : public C2Component, public std::enable_shared_from_this<Component> {
	const Kind &kind;
	const shared_ptr<Interface> about;
	const shared_ptr<C2ComponentInterface> face;

	std::mutex order;	// One start or stop at a time
	std::mutex mutex;	// For all below, but the decoder belongs to the thread
	std::condition_variable news;
	shared_ptr<Listener> listener;
	list<Work> queue;
	std::map<uint64_t, Work> waiting;	// Their pictures are not shown yet
	uint64_t round = 0;	// Counts the flushes
	bool running = false, drain = false, flushed = false;
	std::thread thread;

	OwnVideo *decoder = nullptr;
	shared_ptr<C2BlockPool> pool;
	uint32_t width = 0, height = 0;
	uint8_t last[4] = {};
	bool broken = false;

	void hand(Work work) {
		shared_ptr<Listener> l;
		{ Lock _(mutex); l = listener; }
		list<Work> one;
		one.push_back(std::move(work));
		if (l) l->onWorkDone_nb(weak_from_this(), std::move(one));
	}
	void fail(c2_status_t why) {
		shared_ptr<Listener> l;
		{ Lock _(mutex); l = listener; }
		broken = true;
		if (l) l->onError_nb(weak_from_this(), why);
	}
	static void fill(Work &w, uint32_t flags, const shared_ptr<C2Buffer> &buffer, vector<unique_ptr<C2Param>> &&changes = {}) {
		C2FrameData &o = w->worklets.front()->output;
		o.flags = (C2FrameData::flags_t)flags;
		o.buffers.clear();
		if (buffer) o.buffers.push_back(buffer);
		for (auto &c : changes) o.configUpdate.push_back(std::move(c));
		o.ordinal = w->input.ordinal;
		w->workletsProcessed = 1;
		w->result = C2_OK;
	}
	static Work like(const C2Work &w) {
		Work n(new C2Work);
		n->input.flags = w.input.flags;
		n->input.ordinal = w.input.ordinal;
		n->worklets.emplace_back(new C2Worklet);
		return n;
	}
	Work take(uint64_t index) {
		Lock _(mutex);
		auto i = waiting.find(index);
		if (i == waiting.end()) return nullptr;
		Work w = std::move(i->second);
		waiting.erase(i);
		return w;
	}

	c2_status_t room() {
		if (pool) return C2_OK;
		vector<unique_ptr<C2Param>> found;
		C2BlockPool::local_id_t id = C2BlockPool::BASIC_GRAPHIC;
		c2_status_t e = about->query({}, {C2PortBlockPoolsTuning::output::PARAM_TYPE}, C2_DONT_BLOCK, &found);
		if (e != C2_OK && e != C2_BAD_INDEX) return e;
		if (found.size())
			if (auto *p = C2PortBlockPoolsTuning::output::From(found[0].get()); p && p->flexCount()) id = p->m.values[0];
		return android::GetCodec2BlockPool(id, shared_from_this(), &pool);
	}
	shared_ptr<C2Buffer> picture(const OwnPicture &p, c2_status_t &e) {
		if ((e = room()) != C2_OK) return nullptr;
		shared_ptr<C2GraphicBlock> block;
		// YV12 like Android's own decoders, so the way to the screen is the usual one. The player gives buffers back when they have been shown
		for (;;) {
			e = pool->fetchGraphicBlock((p.width + 1) & ~1u, (p.height + 1) & ~1u, HAL_PIXEL_FORMAT_YV12, {C2MemoryUsage::CPU_READ, C2MemoryUsage::CPU_WRITE}, &block);
			if (e != C2_BLOCKING) break;
			Lock l(mutex);
			if (news.wait_for(l, std::chrono::milliseconds(2), [&] { return !running || flushed; })) { e = C2_CANCELED; return nullptr; }
		}
		if (e != C2_OK) return nullptr;
		{
			C2GraphicView view = block->map().get();
			if ((e = view.error()) != C2_OK) return nullptr;
			if (!copy(p, view)) { e = C2_CORRUPTED; return nullptr; }
		}
		if (memcmp(last, p.color, sizeof last)) {
			memcpy(last, p.color, sizeof last);
			C2StreamColorAspectsInfo::input c(0u);
			Color::read(p.color, c);
			vector<unique_ptr<C2SettingResult>> _;
			about->config({&c}, C2_MAY_BLOCK, &_);
		}
		auto buffer = C2Buffer::CreateGraphicBuffer(block->share(C2Rect(p.width, p.height), C2Fence()));
		buffer->setInfo(about->color());
		return buffer;
	}

	// Hands out what the chip has finished. `ending` is the last piece of a video: it goes out after all others
	bool show(const C2Work *ending) {
		OwnPicture p;
		while (own_video_next(decoder, &p)) {
			const bool end = ending && ending->input.ordinal.frameIndex.peeku() == p.index;
			Work w = end ? like(*ending) : take(p.index);
			if (!w) continue;
			c2_status_t e = C2_OK;
			shared_ptr<C2Buffer> buffer;
			if (!(w->input.flags & C2FrameData::FLAG_DROP_FRAME)) buffer = picture(p, e);
			if (e == C2_CANCELED) {
				if (!end) { fill(w, 0, nullptr); w->result = C2_NOT_FOUND; hand(std::move(w)); }
				return true;
			}
			if (e != C2_OK) {
				ALOGE("%s: no room for a picture of %ux%u: %d", kind.name, p.width, p.height, e);
				fill(w, 0, nullptr); w->result = e; hand(std::move(w));
				fail(e);
				return false;
			}
			vector<unique_ptr<C2Param>> changes;
			if (width != p.width || height != p.height) {
				width = p.width; height = p.height;
				C2StreamPictureSizeInfo::output size(0u, width, height);
				vector<unique_ptr<C2SettingResult>> _;
				if (about->config({&size}, C2_MAY_BLOCK, &_) == C2_OK) changes.push_back(C2Param::Copy(size));
				ALOGI("%s: %ux%u%s", kind.name, width, height, p.ten ? ", 10 bits" : "");
			}
			fill(w, end ? C2FrameData::FLAG_INCOMPLETE : 0, buffer, std::move(changes));
			hand(std::move(w));
		}
		return true;
	}
	// Pieces that bring no picture: the first `count` of them
	void empty(size_t count) {
		while (count--) {
			Work w;
			{
				Lock _(mutex);
				if (waiting.empty()) return;
				w = std::move(waiting.begin()->second);
				waiting.erase(waiting.begin());
			}
			fill(w, 0, nullptr);
			hand(std::move(w));
		}
	}

	void process(Work work, uint64_t mine) {
		const uint32_t flags = work->input.flags;
		const uint64_t index = work->input.ordinal.frameIndex.peeku();
		const bool end = flags & C2FrameData::FLAG_END_OF_STREAM, head = flags & C2FrameData::FLAG_CODEC_CONFIG;
		if (work->worklets.empty()) work->worklets.emplace_back(new C2Worklet);
		vector<C2Param *> changes;
		for (auto &c : work->input.configUpdate) if (c) changes.push_back(c.get());
		if (changes.size()) { vector<unique_ptr<C2SettingResult>> _; about->config(changes, C2_MAY_BLOCK, &_); }
		if (broken) { fill(work, 0, nullptr); work->result = C2_BAD_STATE; hand(std::move(work)); return; }

		bool good = true, data = false;
		// The headers around VP9 and AV1 repeat what the video itself says
		if (work->input.buffers.size() && work->input.buffers[0] && !(head && kind.codec)) {
			C2ReadView in = work->input.buffers[0]->data().linearBlocks().front().map().get();
			if (in.error() != C2_OK) { fill(work, 0, nullptr); work->result = in.error(); hand(std::move(work)); fail(C2_CORRUPTED); return; }
			data = in.capacity() > 0;
			if (data) good = own_video_decode(decoder, in.data(), in.capacity(), index);
		}
		char why[200];
		if (size_t n = own_video_error(decoder, why, sizeof why - 1)) { why[n] = 0; ALOGW("%s: %s", kind.name, why); }
		if (!good) {
			ALOGE("%s: this video is beyond the chip", kind.name);
			fill(work, 0, nullptr); work->result = C2_CORRUPTED; hand(std::move(work));
			fail(C2_CORRUPTED);
			return;
		}
		if (kind.codec == 0 && own_video_delay(decoder) != about->delay() && data && !head) {
			C2PortActualDelayTuning::output delay(own_video_delay(decoder));
			vector<unique_ptr<C2SettingResult>> _;
			if (about->config({&delay}, C2_MAY_BLOCK, &_) == C2_OK) {
				vector<unique_ptr<C2Param>> change;
				change.push_back(C2Param::Copy(delay));
				Work w = like(*work);
				w->input.flags = (C2FrameData::flags_t)0;
				fill(w, C2FrameData::FLAG_INCOMPLETE, nullptr, std::move(change));
				hand(std::move(w));
			}
		}
		if (end) {
			own_video_drain(decoder);
			if (!show(work.get())) { fill(work, 0, nullptr); work->result = C2_CORRUPTED; hand(std::move(work)); return; }
			empty(SIZE_MAX);
			fill(work, C2FrameData::FLAG_END_OF_STREAM, nullptr);
			hand(std::move(work));
		} else if (head || !data) {
			fill(work, flags & C2FrameData::FLAG_CODEC_CONFIG, nullptr);
			hand(std::move(work));
			show(nullptr);
		} else {
			work->input.buffers.clear();
			bool old;
			{
				Lock _(mutex);
				old = round != mine;
				if (!old) waiting[index] = std::move(work);
			}
			if (old) { fill(work, 0, nullptr); work->result = C2_NOT_FOUND; hand(std::move(work)); return; }
			show(nullptr);
			// VP9 and AV1 say at once whether there is a picture. With H.264, one that is this late does not come any more
			size_t late = 0, most = kind.codec ? 0 : own_video_delay(decoder) + 1;
			{ Lock _(mutex); if (waiting.size() > most) late = waiting.size() - most; }
			empty(late);
		}
	}

	void work() {
		pthread_setname_np(pthread_self(), "own-video");
		decoder = own_video_open(kind.codec);
		for (;;) {
			Work next;
			uint64_t mine;
			bool clean, out;
			{
				Lock l(mutex);
				news.wait(l, [&] { return !running || queue.size() || drain; });
				if (!running) break;
				mine = round;
				clean = std::exchange(flushed, false);
				if (queue.size()) { next = std::move(queue.front()); queue.pop_front(); }
				out = queue.empty() && std::exchange(drain, false);
			}
			if (clean) own_video_flush(decoder);
			if (next) process(std::move(next), mine);
			if (out && !broken) { own_video_drain(decoder); if (show(nullptr)) empty(SIZE_MAX); }
		}
		own_video_close(decoder);
		decoder = nullptr;
		pool.reset();
		width = height = 0;
		memset(last, 0, sizeof last);
		broken = false;
	}
	c2_status_t halt() {
		Lock one(order);
		list<Work> gone;	// Let go of outside the lock
		std::map<uint64_t, Work> also;
		{
			Lock _(mutex);
			if (!running) return C2_BAD_STATE;
			running = false;
			gone.swap(queue);
			also.swap(waiting);
		}
		news.notify_all();
		thread.join();
		return C2_OK;
	}

public:
	Component(const Kind &k, c2_node_id_t id, const shared_ptr<C2ReflectorHelper> &helper)
		: kind(k), about(std::make_shared<Interface>(k, helper)), face(std::make_shared<android::SimpleInterface<Interface>>(k.name, id, about)) {}
	~Component() override { halt(); }

	c2_status_t setListener_vb(const shared_ptr<Listener> &l, c2_blocking_t) override {
		Lock _(mutex);
		if (running && l) return C2_BAD_STATE;
		listener = l;
		return C2_OK;
	}
	c2_status_t queue_nb(list<Work> *const items) override {
		{
			Lock _(mutex);
			if (!running) return C2_BAD_STATE;
			queue.splice(queue.end(), *items);
		}
		news.notify_all();
		return C2_OK;
	}
	c2_status_t announce_nb(const vector<C2WorkOutline> &) override { return C2_OMITTED; }
	c2_status_t flush_sm(flush_mode_t, list<Work> *const back) override {
		{
			Lock _(mutex);
			if (!running) return C2_BAD_STATE;
			round++;
			flushed = true;
			drain = false;
			for (auto &w : waiting) back->push_back(std::move(w.second));
			waiting.clear();
			back->splice(back->end(), queue);
		}
		news.notify_all();
		return C2_OK;
	}
	c2_status_t drain_nb(drain_mode_t mode) override {
		if (mode == DRAIN_CHAIN) return C2_OMITTED;
		{
			Lock _(mutex);
			if (!running) return C2_BAD_STATE;
			drain = true;
		}
		news.notify_all();
		return C2_OK;
	}
	c2_status_t start() override {
		Lock one(order);
		Lock _(mutex);
		if (running) return C2_BAD_STATE;
		running = true;
		drain = flushed = false;
		thread = std::thread([this] { work(); });
		return C2_OK;
	}
	c2_status_t stop() override { return halt(); }
	c2_status_t reset() override { halt(); return C2_OK; }
	c2_status_t release() override { halt(); return C2_OK; }
	shared_ptr<C2ComponentInterface> intf() override { return face; }
};
}

shared_ptr<C2Component> make_component(const Kind &k, c2_node_id_t id, const shared_ptr<C2ReflectorHelper> &helper) {
	return std::make_shared<Component>(k, id, helper);
}
