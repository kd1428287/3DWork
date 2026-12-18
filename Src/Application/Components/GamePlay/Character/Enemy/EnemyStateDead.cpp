#include "EnemyStateDead.h"
#include "EnemyTelegraphEffect.h"
#include "../Common/WeaponSetComponent.h"
#include "../../../Physics/Movement/MovementComponent.h"
#include "../../../Physics/Collision/ColliderComponent.h"

void EnemyStateDead::Enter(EnemyStateContext* c)
{
	elapsed_ = 0.0f;
	timer_ = despawnDelay_;
	phase_ = Phase::Linger;

	c->telegraph->Stop();
	c->StopWeaponWind();
	if (c->weaponSet != nullptr) c->weaponSet->StopAllAttacks();
	c->PlaySE(deathSE_);

	c->StopMovement();
	if (c->movement != nullptr) c->movement->SetEnabled(false);
	if (ColliderComponent* collider = c->owner->GetComponent<ColliderComponent>()) {
		collider->SetEnabled(false);
	}
}

void EnemyStateDead::Update(EnemyStateContext* c, float deltaTime)
{
	elapsed_ += deltaTime;
	switch (phase_)
	{
	case Phase::Linger:
		timer_ -= deltaTime;
		if (timer_ > 0.0f) return;
		// 猶予が尽きた。ディゾルブがあれば消えきるまで待ち、無ければすぐ破棄する
		if (c->requester->BeginDespawnDissolve()) {
			phase_ = Phase::Dissolving;
			return;
		}
		phase_ = Phase::Done;
		c->requester->RequestDespawn();
		break;
	case Phase::Dissolving:
		if (!c->requester->IsDespawnDissolveFinished()) return;
		phase_ = Phase::Done;
		c->requester->RequestDespawn();
		break;
	case Phase::Done:
		break;	// 破棄要求は1回だけ
	}
}
