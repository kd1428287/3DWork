#pragma once

#include <mutex>
#include <variant>
#include <vector>

#include "Application/Core/EventBus/EventBus.h"
#include "Application/Core/EventBus/Events/EffectEvents.h"

class ObjectManager;
class GameObject;
class EffectDispatcher;
class ShapeEffectDispatcher;

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// エフェクト発行の窓口。PlayEffect / StopEffect を購読し、名前から粒子かShapeかを解決して出す。
// ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== =====
// ・追従・継続・Shapeはエフェクト用のGameObjectを作る(ParticleEffectComponent / ShapeEffectComponent)
// ・追従なしの単発の粒子は、オブジェクトを作らずEffectDispatcherへ直接発生させる
// イベントはpendingへ積むだけで、実処理はUpdate()で行う(Publishは任意のスレッドから可)。
// Update()はオブジェクトを走査していない場所(更新の最後、Flushの前)で1フレーム1回呼ぶ。
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
class EffectService
{
public:

	EffectService(EventBus& bus, ObjectManager& objectManager, EffectDispatcher& particles, ShapeEffectDispatcher& shapes);

	EffectService(const EffectService&) = delete;
	EffectService& operator=(const EffectService&) = delete;

	void Update();

private:

	using Pending = std::variant<Events::PlayEffect, Events::StopEffect>;

	void Play(const Events::PlayEffect& e);
	void Stop(const Events::StopEffect& e);

	void PlayParticle(const Events::PlayEffect& e);
	void PlayShape(const Events::PlayEffect& e);

	// Stop宛先の検索用に、追従先つきで出したエフェクトを覚えておく
	struct Active
	{
		Handle<GameObject>	object;
		Handle<GameObject>	follow;
		std::string			name;
	};

	ObjectManager&			objectManager_;
	EffectDispatcher&		particles_;
	ShapeEffectDispatcher&	shapes_;

	std::vector<ScopedSubscriber>	subscriptions_;

	std::mutex				pendingMutex_;
	std::vector<Pending>	pending_;

	std::vector<Active>		active_;
};
