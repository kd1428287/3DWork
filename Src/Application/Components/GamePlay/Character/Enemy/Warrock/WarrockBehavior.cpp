

#include "WarrockBehavior.h"
#include "../EnemyStatusController.h"
#include "Application/Components/GamePlay/Character/Judge/Enemy/EnemyTrees.h"

std::unique_ptr<IBTNode<EnemyJudge>> WarrockBehavior::BuildTree(EnemyJudge* /*owner*/)
{
	return EnemyTrees::BuildWarrock();
}

// --- IEnemyBehavior -------------------------------------------------------
void WarrockBehavior::OnSpawned(EnemyStatusController* owner)
{
	RequestReaction(owner, "Roar", ReactionPriority::Spawn);
	owner->PlaySE(owner->GetSoundData().roar);
}


