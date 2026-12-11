
#pragma once
#include "../StandardEnemyBehavior.h"

// チュートリアル用Mutantの振る舞い。BTはEnemyTrees::BuildMutant()(近づいてSwipeのみ)。
class MutantBehavior : public StandardEnemyBehavior
{
public:
	std::unique_ptr<IBTNode<EnemyJudge>> BuildTree(EnemyJudge* owner) override;
};
