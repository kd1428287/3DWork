#pragma once
#include <memory>
#include "EnemyJudge.h"

// 敵種ごとのBT。AIの作り込みはここ(EnemyTrees.cpp)で行う。
namespace EnemyTrees
{
	std::unique_ptr<IBTNode<EnemyJudge>> BuildWarrock();
	std::unique_ptr<IBTNode<EnemyJudge>> BuildMutant();
}
