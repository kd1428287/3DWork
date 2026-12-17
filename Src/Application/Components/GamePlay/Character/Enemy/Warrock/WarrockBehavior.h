

#pragma once
#include "../StandardEnemyBehavior.h"

// Warrock(武器を持たない大型モンスター)の振る舞い。
// 共通の反応はStandardEnemyBehavior、BTはEnemyTrees::BuildWarrock()、ここは登場時の咆哮だけを持つ。
class WarrockBehavior : public StandardEnemyBehavior
{
public:
	std::unique_ptr<IBTNode<EnemyJudge>> BuildTree(EnemyJudge* owner) override;
	void OnSpawned(EnemyStatusController* owner) override;
};


