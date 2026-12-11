
#include "MutantBehavior.h"
#include "Application/Components/GamePlay/Character/Judge/Enemy/EnemyTrees.h"

std::unique_ptr<IBTNode<EnemyJudge>> MutantBehavior::BuildTree(EnemyJudge* /*owner*/)
{
	return EnemyTrees::BuildMutant();
}
