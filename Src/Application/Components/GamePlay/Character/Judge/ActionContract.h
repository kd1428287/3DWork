
#pragma once
#include <cstdint>
#include <string>
// Math::Vector3の取得元。専用のMathヘッダがあればそちらへ差し替える。
#include "Application/Definitions/Character/Common/CharacterDefinitionCommon.h"

// 判断層が実行側へ出す要求の語彙。判断層はこの型だけを知り、ステート型は知らない。

enum class ActionKind { None, Attack, Evade, Guard, Charge, Reaction, Fatality, Other };

enum class ActionResult { Running, Completed, Interrupted, Rejected };

// idが0なら要求は拒否されている。
struct ActionTicket
{
	uint32_t id = 0;
	bool IsValid() const { return id != 0; }
};

// 数値が小さいほど優先度が高い(0が最優先)。
enum class ReactionPriority : int { GetUp = 0, BigStagger = 1, Deflected = 2, HitReaction = 3, Spawn = 4 };

// 技データはホスト側でid解決する。
// attackIdが空ならホストが次の技を選ぶ(コンボ継続)。variantでチャージ攻撃を指定する。
enum class AttackVariant { Normal, Charge };
struct AttackRequest   { std::string attackId; AttackVariant variant = AttackVariant::Normal; };
struct EvadeRequest    { Math::Vector3 direction; };
struct GuardRequest    {};
struct ReactionRequest { std::string key; int priority = 0; };
struct FatalityRequest {};

enum class Gait { Idle, Walk, Run };

// directionは正規化済み。speedが0以下ならホストが決める。Idleは停止。
struct MoveIntent
{
	Math::Vector3 direction;
	float speed = 0.0f;
	Gait gait = Gait::Idle;
};

// 最小限に保つ(広げるのは容易だが狭めるのは難しい)。
struct ActionPhaseInfo
{
	ActionKind kind = ActionKind::None;
	int phase = 0;
	float elapsed = 0.0f;
};


