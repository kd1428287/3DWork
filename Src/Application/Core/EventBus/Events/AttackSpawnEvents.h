#pragma once
#include "CombatEvents.h"
#include "Application/Definitions/Character/Common/CombatData.h"

namespace Events
{
	// 独立した攻撃判定オブジェクトの生成依頼(シーンのEventBusで発行する)
	struct SpawnAttack : public Event
	{
		std::string prefab;
		Math::Vector3 position;
		Math::Quaternion rotation;
		Handle<GameObject> owner;
		AttackDamageData damageData;
		AttackVisualData visualData;
	};
}
