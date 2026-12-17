#include "EnemyStateFatalized.h"
#include <cfloat>
#include "Application/Definitions/Character/Enemy/EnemyCombatBehaviorDefinition.h"
#include "Application/Core/EventBus/Events/CombatEvents.h"

void EnemyStateFatalized::Enter(EnemyStateContext* c)
{
	elapsed_ = 0.0f;
	timer_ = c->combat->fatalityTimeoutSeconds;
}

void EnemyStateFatalized::Update(EnemyStateContext* c, float deltaTime)
{
	elapsed_ += deltaTime;

	// 保険: プレイヤー側がFatalityFinishedを送らなかった場合に自分で発行する
	timer_ -= deltaTime;
	if (timer_ <= 0.0f) {
		timer_ = FLT_MAX;	// 1回だけ発行する
		c->owner->GetLocalEventBus().Publish(Events::FatalityFinished());
	}
}
