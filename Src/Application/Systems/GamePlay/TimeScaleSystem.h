#pragma once

#include <algorithm>
#include "Application/Core/EventBus/Events/TimeScaleEvents.h"

// 最終速度 = global × layer(Mask) × object。同一スコープ内の複数要求は最小値を採用する。
// 要求は「保持(duration)→戻り(recoverDuration)」の2段階で、戻り中の倍率はイージングで1.0へ近づく。
// Update(dt)には実時間(unscaled)のdtを渡すこと(スケール済みだと0.0の要求が解除されない)。
class TimeScaleSystem
{
public:
	explicit TimeScaleSystem(EventBus& bus, ObjectManager& objManager)
		: eventBus_(bus), objManager_(objManager)
	{
		subscriptions_.emplace_back(bus.SubscribeScoped<Events::ChangeGlobalTimeScale>(
			[this](const Events::ChangeGlobalTimeScale& e) { OnChangeGlobalTimeScale(e); }));

		subscriptions_.emplace_back(bus.SubscribeScoped<Events::ChangeMaskTimeScale>(
			[this](const Events::ChangeMaskTimeScale& e) { OnChangeMaskTimeScale(e); }));

		subscriptions_.emplace_back(bus.SubscribeScoped<Events::ChangeObjectTimeScale>(
			[this](const Events::ChangeObjectTimeScale& e) { OnChangeObjectTimeScale(e); }));

		subscriptions_.emplace_back(bus.SubscribeScoped<Events::CancelTimeScaleRequest>(
			[this](const Events::CancelTimeScaleRequest& e) { OnCancelRequest(e); }));
	}

	void Update(float dt)
	{
		expired_.clear();
		dirtyObjects_.clear();

		// 戻り中の要求は倍率が毎フレーム変わるため、該当スコープだけ後で再適用する
		const bool globalDirty = Tick(globalRequests_, dt, expired_);

		uint8_t maskDirty = 0;
		for (auto& [mask, list] : maskRequests_)
		{
			if (Tick(list, dt, expired_)) maskDirty |= mask;
		}

		for (auto& [handle, list] : objectRequests_)
		{
			if (!handle.IsValid())
			{
				for (const auto& r : list) expired_.push_back(r.id);
				continue;
			}
			if (Tick(list, dt, expired_)) dirtyObjects_.push_back(handle);
		}

		for (uint64_t id : expired_)
		{
			CancelRequest(id);
		}

		if (globalDirty) ApplyGlobal();
		if (maskDirty) ApplyMask(maskDirty);
		for (const auto& handle : dirtyObjects_) ApplyObject(handle);
	}

private:
	// --- 内部データ構造 ---------------------------------------------

	// timeScale操作1件分。1回のChange*TimeScaleイベントにつき1つ生成される。
	struct TimeScaleRequest
	{
		uint64_t id = 0;
		float scale = 1.0f;
		float hold = -1.0f;		// 保持する長さ。負の値 = 無期限
		float recover = 0.0f;	// 保持後に1.0へ戻る長さ
		Events::TimeScaleEasing easing = Events::TimeScaleEasing::Linear;
		float elapsed = 0.0f;
	};

	// CancelTimeScaleRequestEventが来た時、どのコンテナのどのキーに
	// 対応する要求かを逆引きするための情報。
	enum class RequestCategory : uint8_t { Global, Mask, Object };
	struct RequestLocation
	{
		RequestCategory category = RequestCategory::Global;
		uint8_t mask = 0;
		Handle<GameObject> object;
	};

	// --- イベントハンドラ ---------------------------------------------

	void OnChangeGlobalTimeScale(const Events::ChangeGlobalTimeScale& e)
	{
		const uint64_t id = IssueRequestId();
		globalRequests_.push_back({ id, e.timeScale, e.duration, e.recoverDuration, e.easing });
		requestLocations_[id] = RequestLocation{ RequestCategory::Global, 0, {} };
		ApplyGlobal();
		e.issuedRequestId = id;
	}

	void OnChangeMaskTimeScale(const Events::ChangeMaskTimeScale& e)
	{
		const uint64_t id = IssueRequestId();
		maskRequests_[e.mask].push_back({ id, e.timeScale, e.duration, e.recoverDuration, e.easing });
		requestLocations_[id] = RequestLocation{ RequestCategory::Mask, e.mask, {} };
		ApplyMask(e.mask);
		NotifyIssued(id);
		e.issuedRequestId = id;
	}

	void OnChangeObjectTimeScale(const Events::ChangeObjectTimeScale& e)
	{
		if (!e.target.IsValid()) return;

		const uint64_t id = IssueRequestId();
		objectRequests_[e.target].push_back({ id, e.timeScale, e.duration, e.recoverDuration, e.easing });
		requestLocations_[id] = RequestLocation{ RequestCategory::Object, 0, e.target };
		ApplyObject(e.target);
		NotifyIssued(id);
		e.issuedRequestId = id;
	}

	void OnCancelRequest(const Events::CancelTimeScaleRequest& e)
	{
		CancelRequest(e.requestId);
	}

	// --- 要求の発行・解除 -----------------------------------------------

	uint64_t IssueRequestId() { return nextRequestId_++; }

	void NotifyIssued(uint64_t id)
	{
		Events::TimeScaleRequestIssued issued;
		issued.requestId = id;
		eventBus_.Publish(issued);
	}

	// idで指定された要求を1件だけ取り除き、影響を受けるスコープを再計算して適用し直す。
	// 要求が空になったキーはここで消す。
	void CancelRequest(uint64_t id)
	{
		auto locIt = requestLocations_.find(id);
		if (locIt == requestLocations_.end()) return;

		const RequestLocation loc = locIt->second;
		requestLocations_.erase(locIt);

		switch (loc.category)
		{
		case RequestCategory::Global:
			RemoveById(globalRequests_, id);
			ApplyGlobal();
			break;

		case RequestCategory::Mask:
		{
			auto it = maskRequests_.find(loc.mask);
			if (it != maskRequests_.end())
			{
				RemoveById(it->second, id);
				if (it->second.empty()) maskRequests_.erase(it);
			}
			ApplyMask(loc.mask);
			break;
		}

		case RequestCategory::Object:
		{
			auto it = objectRequests_.find(loc.object);
			if (it != objectRequests_.end())
			{
				RemoveById(it->second, id);
				if (it->second.empty()) objectRequests_.erase(it);
			}
			ApplyObject(loc.object);
			break;
		}
		}
	}

	static void RemoveById(std::vector<TimeScaleRequest>& list, uint64_t id)
	{
		list.erase(std::remove_if(list.begin(), list.end(),
			[id](const TimeScaleRequest& r) { return r.id == id; }),
			list.end());
	}

	// 期限付きの要求だけ経過時間を進め、保持+戻りを終えたものをexpiredへ積む。
	// 戻り中(倍率が変化中)の要求があればtrueを返す。
	static bool Tick(std::vector<TimeScaleRequest>& list, float dt, std::vector<uint64_t>& expired)
	{
		bool recovering = false;
		for (auto& r : list)
		{
			if (r.hold < 0.0f) continue; // 無期限
			r.elapsed += dt;
			if (r.elapsed >= r.hold + r.recover) expired.push_back(r.id);
			if (r.elapsed > r.hold) recovering = true;
		}
		return recovering;
	}

	// 戻りの曲線。tは0〜1、戻り値も0〜1。
	static float Ease(Events::TimeScaleEasing easing, float t)
	{
		switch (easing)
		{
		case Events::TimeScaleEasing::EaseIn:     return t * t;
		case Events::TimeScaleEasing::EaseOut:    return 1.0f - (1.0f - t) * (1.0f - t);
		case Events::TimeScaleEasing::SmoothStep: return t * t * (3.0f - 2.0f * t);
		default:                                  return t;
		}
	}

	// 要求の現在の倍率。保持中はscale、戻り中はscaleから1.0へイージングで近づく。
	static float Evaluate(const TimeScaleRequest& r)
	{
		const float scale = std::max(0.0f, r.scale);
		if (r.hold < 0.0f || r.recover <= 0.0f || r.elapsed <= r.hold) return scale;

		const float t = std::clamp((r.elapsed - r.hold) / r.recover, 0.0f, 1.0f);
		return scale + (1.0f - scale) * Ease(r.easing, t);
	}

	// 生きている要求群の中から最も強い効果(最小の倍率)を選ぶ。
	// 要求が1つも無ければ通常速度(1.0)に戻す。
	static float ComputeAggregate(const std::vector<TimeScaleRequest>& list)
	{
		if (list.empty()) return 1.0f;
		float result = Evaluate(list.front());
		for (const auto& r : list) result = std::min(result, Evaluate(r));
		return result;
	}

	void ApplyGlobal()
	{
		objManager_.SetTimeScale(ComputeAggregate(globalRequests_));
	}

	// changedの各ビットについて、そのビットを含む全Mask要求の最小値を再集約する。
	void ApplyMask(uint8_t changed)
	{
		for (int i = 0; i < 8; ++i)
		{
			const uint8_t bit = static_cast<uint8_t>(1u << i);
			if (!(changed & bit)) continue;

			float scale = 1.0f;
			bool found = false;
			for (const auto& [mask, list] : maskRequests_)
			{
				if (!(mask & bit)) continue;
				const float s = ComputeAggregate(list);
				scale = found ? std::min(scale, s) : s;
				found = true;
			}
			objManager_.SetLayerTimeScale(bit, scale);
		}
	}

	void ApplyObject(const Handle<GameObject>& handle)
	{
		GameObject* obj = handle.Resolve();
		if (!obj) return;

		auto it = objectRequests_.find(handle);
		const float scale = (it != objectRequests_.end()) ? ComputeAggregate(it->second) : 1.0f;
		obj->SetTimeScale(scale);
	}

	// --- メンバ ---------------------------------------------------------

	EventBus& eventBus_;
	ObjectManager& objManager_;
	std::vector<ScopedSubscriber> subscriptions_;

	std::vector<TimeScaleRequest> globalRequests_;
	std::unordered_map<uint8_t, std::vector<TimeScaleRequest>> maskRequests_;
	std::unordered_map<Handle<GameObject>, std::vector<TimeScaleRequest>> objectRequests_;

	std::unordered_map<uint64_t, RequestLocation> requestLocations_;

	// Update内で再利用する作業用バッファ
	std::vector<uint64_t> expired_;
	std::vector<Handle<GameObject>> dirtyObjects_;

	uint64_t nextRequestId_ = 1;
};
