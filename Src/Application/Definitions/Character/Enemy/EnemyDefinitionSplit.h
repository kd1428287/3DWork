#pragma once
#include "EnemyAIData.h"
#include "EnemyJudgeData.h"
#include "EnemyCombatBehaviorDefinition.h"

// 敵1体分の実行時データ。判断層・実行層・移動アニメに分けて渡す。
struct EnemyDefinition
{
	EnemyJudgeData judge;
	EnemyCombatBehaviorDefinition combat;
	EnemyMovementAnimationData movement;
};

// 読み込み用の平坦なEnemyAIData(Prefab JSONの形)を、役割別の実行時データへ分ける。
// JSONの形は変えず、分割はここ1箇所で行う。
inline EnemyDefinition SplitEnemyAIData(const EnemyAIData& data)
{
	EnemyDefinition def;

	def.judge.patrolPoints = data.patrolPoints;
	def.judge.patrolSpeed = data.patrolSpeed;
	def.judge.chaseSpeed = data.chaseSpeed;
	def.judge.idleDuration = data.idleDuration;
	def.judge.detectionRange = data.detectionRange;
	def.judge.loseTargetRange = data.loseTargetRange;
	def.judge.maintainDistance = data.maintainDistance;
	def.judge.attackIntervalDuration = data.attackIntervalDuration;

	// 技はプールごとに選択用へ、全体を実行用の1本へ分ける(idで一意)。
	auto toSelection = [](const EnemyAttackDefinition& a) {
		EnemyAttackSelection s;
		s.id = a.id;
		s.isEntry = a.isEntry;
		s.comboLinks = a.comboLinks;
		s.intervalAfter = a.intervalAfter;
		s.minRange = a.minRange;
		s.maxRange = a.maxRange;
		s.weight = a.weight;
		return s;
	};
	auto toExecution = [](const EnemyAttackDefinition& a) {
		EnemyAttackExecution e;
		e.id = a.id;
		e.name = a.name;
		e.attackData = a.attackData;
		e.isInterruptible = a.isInterruptible;
		e.hasComboLinks = !a.comboLinks.empty();
		e.facing = a.facing;
		e.telegraph = a.telegraph;
		return e;
	};
	for (const auto& a : data.attacks) {
		def.judge.attacks.push_back(toSelection(a));
		def.combat.attacks.push_back(toExecution(a));
	}
	for (const auto& a : data.gapCloserAttacks) {
		def.judge.gapCloserAttacks.push_back(toSelection(a));
		def.combat.attacks.push_back(toExecution(a));
	}

	def.combat.hyperArmor = data.hyperArmor;
	def.combat.oneShotAnimations = data.oneShotAnimations;
	def.combat.reactionTable = data.reactionTable;
	def.combat.postDeathLingerSeconds = data.postDeathLingerSeconds;
	def.combat.brokenDurationSeconds = data.brokenDurationSeconds;
	def.combat.brokenTimeoutHealRatio = data.brokenTimeoutHealRatio;
	def.combat.fatalityTimeoutSeconds = data.fatalityTimeoutSeconds;
	def.combat.fatality = data.fatality;
	def.combat.rootMotionBoneName = data.rootMotionBoneName;

	def.movement = data.movementAnimations;
	return def;
}
