#pragma once
#include "Application/Factories/Prefab/PrefabSpawner.h"
#include "Application/Core/EventBus/Events/AttackSpawnEvents.h"

// 生成依頼を受けてPrefabを実体化し、持ち主と攻撃データを渡す
class AttackSpawnService
{
public:
	AttackSpawnService(PrefabSpawner& spawner, EventBus& sceneBus);

private:
	void Spawn(const Events::SpawnAttack& request);

	PrefabSpawner& spawner_;
	ScopedSubscriber subscriber_;
};
