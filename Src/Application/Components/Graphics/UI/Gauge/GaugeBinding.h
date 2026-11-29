#pragma once
#include <optional>
#include "GaugeBar.h"
#include "Application/Core/EventBus/Events/CombatEvents.h"
#include "../../../GamePlay/Character/Common/HealthComponent.h"
#include "../../../GamePlay/Character/Common/PostureComponent.h"
#include "../../../GamePlay/Character/Player/PlayerInkGaugeComponent.h"

// 種類に対応する割合を対象から読む。対象がその値を持たなければnullopt
inline std::optional<float> ReadGaugeRatio(GameObject& obj, GaugeBarType type)
{
	switch (type)
	{
	case GaugeBarType::Health:
		if (auto* health = obj.GetComponent<HealthComponent>()) return health->GetRatio();
		break;
	case GaugeBarType::Posture:
		if (auto* posture = obj.GetComponent<PostureComponent>()) return posture->GetRatio();
		break;
	case GaugeBarType::Ink:
		if (auto* ink = obj.GetComponent<PlayerInkGaugeComponent>())
		{
			return ink->GetMax() > 0 ? (float)ink->GetCurrent() / (float)ink->GetMax() : 0.0f;
		}
		break;
	}
	return std::nullopt;
}

// ゲージの表示対象を保持し、死亡だけをイベントで受け取る
class GaugeBinding
{
public:
	GaugeBinding() = default;
	// ラムダがthisを握るのでコピー/ムーブ禁止
	GaugeBinding(const GaugeBinding&) = delete;
	GaugeBinding& operator=(const GaugeBinding&) = delete;

	// 対象のローカルバスは破棄時にダングリングになるため、シーン全体のバスを渡す
	void Init(EventBus& bus)
	{
		diedSub_ = bus.SubscribeScoped<Events::Died>(
			[this](const Events::Died& e) {
				if (e.source != target_) return;
				died_ = true; });
	}

	// 対象が変わったらtrue
	bool SetTarget(Handle<GameObject> target)
	{
		if (!(target != target_)) return false;
		target_ = target;
		died_ = false;
		return true;
	}

	GameObject* Resolve() { return target_.Resolve(); }
	bool IsDied() const { return died_; }

private:
	Handle<GameObject> target_;
	bool died_ = false;
	ScopedSubscriber diedSub_;
};
