#pragma once
#include <string>
#include <vector>
#include "EnemyAIData.h"	// EnemyComboLink

// 判断層(EnemyJudge)が技の選択に使う値。実行に使う値(attackData等)は持たない。
struct EnemyAttackSelection
{
	std::string id;
	bool isEntry = true;			// falseならコンボ専用(単発の抽選候補にしない)
	std::vector<EnemyComboLink> comboLinks;
	float intervalAfter = -1.0f;	// 攻撃後インターバル。負ならattackIntervalDuration
	float minRange = 0.0f;
	float maxRange = 2.0f;
	float weight = 1.0f;
};

// 判断層が読む敵データ(索敵・巡回・追跡・技選択)。
struct EnemyJudgeData
{
	// attacks/gapCloserAttacksを横断してidで技を探す。無ければnullptr。
	const EnemyAttackSelection* FindAttack(const std::string& id) const
	{
		if (id.empty()) return nullptr;
		for (const auto* pool : { &attacks, &gapCloserAttacks }) {
			for (const auto& atk : *pool) if (atk.id == id) return &atk;
		}
		return nullptr;
	}

	std::vector<Math::Vector3> patrolPoints;
	float patrolSpeed = 1.5f;
	float chaseSpeed = 3.0f;
	float idleDuration = 1.5f;
	float detectionRange = 30.0f;
	float loseTargetRange = 9.0f;
	float maintainDistance = 3.0f;
	float attackIntervalDuration = 0.0f;

	std::vector<EnemyAttackSelection> attacks;				// 近接プール
	std::vector<EnemyAttackSelection> gapCloserAttacks;		// 間合い詰め専用プール
};
