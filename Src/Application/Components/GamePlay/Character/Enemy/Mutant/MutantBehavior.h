#pragma once
#include "../StandardEnemyBehavior.h"

// チュートリアル用Mutantの判断層。BTは「近づく→Swipe」のみ(割り込み演出はStandardEnemyBehavior)。
class MutantBehavior : public StandardEnemyBehavior
{
public:
	std::unique_ptr<IBTNode<EnemyAIController>> BuildTree(EnemyAIController* owner) override;
};
