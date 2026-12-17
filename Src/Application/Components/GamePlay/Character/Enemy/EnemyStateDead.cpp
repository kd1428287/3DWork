#include "EnemyStateDead.h"
#include "EnemyTelegraphEffect.h"
#include "../Common/WeaponSetComponent.h"
#include "../../../Physics/Movement/MovementComponent.h"
#include "../../../Physics/Collision/ColliderComponent.h"

void EnemyStateDead::Enter(EnemyStateContext* c)
{
	elapsed_ = 0.0f;
	timer_ = despawnDelay_;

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
	timer_ -= deltaTime;
	if (timer_ <= 0.0f) c->requester->RequestDespawn();
}
