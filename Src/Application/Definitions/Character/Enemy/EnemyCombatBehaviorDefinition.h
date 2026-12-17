#pragma once
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>
#include "EnemyAIData.h"

// 実行側(EnemyStatusController/各ステート)が技の実行に使う値。選択に使う値は持たない。
struct EnemyAttackExecution
{
	std::string id;
	std::string name;
	AttackData attackData;
	bool isInterruptible = false;	// 溜め中に、canInterruptの攻撃で中断できるか
	bool hasComboLinks = false;		// 繋ぎ先があるか(無ければコンボ判定を問い合わせない)
	EnemyAttackFacingData facing;
	EnemyAttackTelegraphData telegraph;
};

// 実行側が読む敵データ。PlayerCombatBehaviorDefinitionと対になる。
struct EnemyCombatBehaviorDefinition
{
	// 近接/間合い詰めの両プールを横断してidで技を探す。無ければnullptr。
	const EnemyAttackExecution* FindAttack(const std::string& id) const
	{
		if (id.empty()) return nullptr;
		for (const auto& atk : attacks) if (atk.id == id) return &atk;
		return nullptr;
	}

	std::vector<EnemyAttackExecution> attacks;

	bool hyperArmor = true;
	std::unordered_map<std::string, MotionClipData> oneShotAnimations;
	EnemyReactionTable reactionTable;

	float postDeathLingerSeconds = 1.0f;
	float brokenDurationSeconds = 5.0f;
	float brokenTimeoutHealRatio = 0.3f;
	float fatalityTimeoutSeconds = 10.0f;
	std::optional<FatalityData> fatality;
	std::string rootMotionBoneName = "mixamorig:Hips";
};
