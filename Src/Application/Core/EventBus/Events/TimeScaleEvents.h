#pragma once

#include "Application/Core/EventBus/Events/Event.h"

class GameObject;

namespace Events
{
	// 保持後に通常速度(1.0)へ戻る時の曲線
	enum class TimeScaleEasing { Linear, EaseIn, EaseOut, SmoothStep, Count };

	// シーン全体のタイムスケール変更リクエスト
	struct ChangeGlobalTimeScale : public Event
	{
		float timeScale = 1.0f;
		float duration = -1.0f;		// 保持する長さ。負の値は無期限
		float recoverDuration = 0.0f;	// 保持後に1.0へ戻る長さ(0なら即時)
		TimeScaleEasing easing = TimeScaleEasing::Linear;
		mutable uint64_t issuedRequestId = 0; // TimeScaleSystemが発行直後に書き込む
	};

	// 特定のObjectFlagsマスクに一致するオブジェクト群のタイムスケール変更リクエスト
	struct ChangeMaskTimeScale : public Event
	{
		uint8_t mask = 0;
		float timeScale = 1.0f;
		float duration = -1.0f;
		float recoverDuration = 0.0f;
		TimeScaleEasing easing = TimeScaleEasing::Linear;
		mutable uint64_t issuedRequestId = 0; // TimeScaleSystemが発行直後に書き込む
	};

	// 特定の1個体に対するタイムスケール変更リクエスト
	struct ChangeObjectTimeScale : public Event
	{
		Handle<GameObject> target;
		float timeScale = 1.0f;
		float duration = -1.0f;
		float recoverDuration = 0.0f;
		TimeScaleEasing easing = TimeScaleEasing::Linear;
		mutable uint64_t issuedRequestId = 0; // TimeScaleSystemが発行直後に書き込む(無効なtargetなら0のまま)
	};

	// 無期限(duration < 0)で適用したタイムスケール要求のキャンセル
	struct CancelTimeScaleRequest : public Event
	{
		uint64_t requestId = 0;
	};

	// リクエスト受理時に発行元へ払い出されたIDを通知するイベント
	struct TimeScaleRequestIssued : public Event
	{
		uint64_t requestId = 0;
	};

	// --- Helper Functions ---

	// maskが0ならシーン全体、それ以外ならそのマスクに一致するオブジェクト群が対象
	inline void PublishHitStop(EventBus& bus, float scale, float duration,
		float recover = 0.0f, TimeScaleEasing easing = TimeScaleEasing::Linear, uint8_t mask = 0)
	{
		if (mask != 0)
		{
			ChangeMaskTimeScale e;
			e.mask = mask;
			e.timeScale = scale;
			e.duration = duration;
			e.recoverDuration = recover;
			e.easing = easing;
			bus.Publish(e);
			return;
		}

		ChangeGlobalTimeScale e;
		e.timeScale = scale;
		e.duration = duration;
		e.recoverDuration = recover;
		e.easing = easing;
		bus.Publish(e);
	}

	inline void PublishPause(EventBus& bus, uint64_t& outRequestId)
	{
		ChangeGlobalTimeScale e;
		e.timeScale = 0.0f;
		e.duration = -1.0f;
		bus.Publish(e);
		outRequestId = e.issuedRequestId;
	}

	// 特定の1個体だけを止める。解除にはPublishPauseCancelへoutRequestIdを渡す
	inline void PublishObjectPause(EventBus& bus, Handle<GameObject> target, uint64_t& outRequestId)
	{
		ChangeObjectTimeScale e;
		e.target = target;
		e.timeScale = 0.0f;
		e.duration = -1.0f;
		bus.Publish(e);
		outRequestId = e.issuedRequestId;
	}

	inline void PublishPauseCancel(EventBus& bus, uint64_t requestId)
	{
		CancelTimeScaleRequest e;
		e.requestId = requestId;
		bus.Publish(e);
	}
}
