

#pragma once

#include "EnemyAIData.h"
#include "EnemyStatusControllerConfig.h"
#include "Application/Definitions/Loaders/DefinitionJson.h" // Math::Vector3 / MotionClipData / AttackData のJSON変換
#include "Application/Definitions/Json/KdJson.h"

// ============================================================
// EnemyAIData(Enemy1体分の挙動パラメータ)のJSON変換。
// EnemyAIパラメータとしてPrefab(JSON)から直接読み込むために使う。
// AttackData/MotionClipData/Math::Vector3はDefinitionJson.h側で
// 変換済みのため、ここではEnemyAIData固有の型だけを定義する。
// フィールド追加時はEnemyAIData.h側とこのファイル両方に足すこと。
//
// COMPONENT_PARAMS_DEFINE_TYPEの説明・理由はKdJson.hのコメントを参照。
// ============================================================

// 未知の名前は先頭(None)になる。
NLOHMANN_JSON_SERIALIZE_ENUM(TelegraphType, {
	{ TelegraphType::None,   "None" },
	{ TelegraphType::Normal, "Normal" },
	{ TelegraphType::Danger, "Danger" },
	})

COMPONENT_PARAMS_DEFINE_TYPE(EnemyAttackFacingData,
	windupTurnSpeed, activeTurnSpeed)

COMPONENT_PARAMS_DEFINE_TYPE(EnemyAttackTelegraphData,
	type, effectName, anchorSlot, offset, leadTime)

COMPONENT_PARAMS_DEFINE_TYPE(EnemyComboLink, nextAttackId, chance, minRange, maxRange, priority)

COMPONENT_PARAMS_DEFINE_TYPE(EnemyAttackDefinition,
	id, name,isEntry, comboLinks,intervalAfter, attackData, minRange, maxRange, weight, isInterruptible, facing, telegraph)

COMPONENT_PARAMS_DEFINE_TYPE(EnemyMovementAnimationData,
	idle, walk, run)

COMPONENT_PARAMS_DEFINE_TYPE(FatalityPlacement, localOffset, relativeYaw)

// 未知の名前は先頭(Victim)になる。
NLOHMANN_JSON_SERIALIZE_ENUM(FatalityCueAnchor, {
	{ FatalityCueAnchor::Victim, "Victim" },
	{ FatalityCueAnchor::Player, "Player" },
	})

COMPONENT_PARAMS_DEFINE_TYPE(FatalityCue,
	phase, anchor, bone, offset, direction, actions)

COMPONENT_PARAMS_DEFINE_TYPE(FatalityData,
	playerClip, placement, maxDistance, halfAngle, alignDuration, turnToTargetSeconds, holdPoseOnDeath, cues)

// std::optional<FatalityData>の変換。キーが無い/nullなら致命できない敵として扱う。
namespace nlohmann
{
	template <>
	struct adl_serializer<std::optional<FatalityData>>
	{
		template <typename BasicJsonType>
		static void to_json(BasicJsonType& j, const std::optional<FatalityData>& value)
		{
			if (value.has_value()) j = *value;
			else j = nullptr;
		}

		template <typename BasicJsonType>
		static void from_json(const BasicJsonType& j, std::optional<FatalityData>& value)
		{
			if (j.is_null()) value.reset();
			else value = j.template get<FatalityData>();
		}
	};
}

COMPONENT_PARAMS_DEFINE_TYPE(EnemyReactionTable,
	hitReaction, bigStagger, attackDeflected, getUp, dying, broken, fatalized)

COMPONENT_PARAMS_DEFINE_TYPE(EnemyAIData,
	patrolPoints, patrolSpeed, chaseSpeed, idleDuration, detectionRange, loseTargetRange,
	maintainDistance, attackIntervalDuration, hyperArmor, attacks, gapCloserAttacks,
	movementAnimations, oneShotAnimations, reactionTable, postDeathLingerSeconds,
	brokenDurationSeconds, brokenTimeoutHealRatio, fatalityTimeoutSeconds,
	rootMotionBoneName, fatality)

// EnemyStatusControllerの初期設定。キーの並びは旧EnemyAIControllerParamsと同じ。
COMPONENT_PARAMS_DEFINE_TYPE(EnemyStatusControllerConfig, behavior, attackTablePath, data)
