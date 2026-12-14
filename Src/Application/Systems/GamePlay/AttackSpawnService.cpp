#include "AttackSpawnService.h"
#include "Application/Components/GamePlay/Character/Common/AttackSourceComponent.h"
#include "Application/Components/Physics/Collision/ColliderComponent.h"

AttackSpawnService::AttackSpawnService(PrefabSpawner& spawner, EventBus& sceneBus)
	: spawner_(spawner)
{
	subscriber_ = sceneBus.SubscribeScoped<Events::SpawnAttack>(
		[this](const Events::SpawnAttack& e) { Spawn(e); });
}

void AttackSpawnService::Spawn(const Events::SpawnAttack& request)
{
	GameObject* owner = request.owner.Resolve();
	if (owner == nullptr) return;

	GameObject* object = spawner_.SpawnDeferred(request.prefab, request.position, request.rotation).Resolve();
	if (object == nullptr) return;

	AttackSourceComponent* source = object->GetComponent<AttackSourceComponent>();
	if (source == nullptr) return;

	// 離れた判定を弾かれても、持ち主は怯ませない
	AttackDamageData damage = request.damageData;
	damage.isReboundable = false;

	source->SetOwner(request.owner);
	source->SetAttackDamageData(damage);
	source->SetAttackVisualData(request.visualData);

	// 持ち主自身には当てない
	if (ColliderComponent* collider = object->GetComponent<ColliderComponent>()) {
		collider->IgnoreCollisionWith(owner);
	}
}
