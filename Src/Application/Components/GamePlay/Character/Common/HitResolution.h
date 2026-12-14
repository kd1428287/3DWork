#pragma once
#include "Application/Definitions/Character/Common/CombatData.h"
#include "Application/Core/EventBus/Events/CombatEvents.h"

// 被弾の裁定・適用・演出の間で受け渡すデータと、副作用のない裁定関数。
// コンポーネントやQueryには依存しない。

enum class HitType { Hit, Block, Parry };

// 裁定の入力。Queryへの問い合わせ結果を値にしたもの。
struct HitJudgeState
{
	bool inParryWindow = false;
	bool guarding = false;
	bool hyperArmor = false;
};

// 裁定の出力。倍率計算まで済んだ最終値。
struct HitOutcome
{
	HitType type = HitType::Hit;
	float healthDamage = 0.0f;
	float postureDamage = 0.0f;
	float attackerPostureDamage = 0.0f; // パリィ時のみ使う
	bool armored = false;				// ブロックのうち、ガードではなくハイパーアーマーだけで受けた場合
	bool attackerRebounds = true;		// パリィ時に攻撃側が怯むか
};

// 適用の結果。後続の通知の分岐に使う。
struct ApplyResult
{
	bool died = false;
	bool postureBroken = false;
};

// 裁定結果の通知データ。Events::HitOccurredで演出システムへ渡す(全て値)。
struct HitResolved
{
	HitType type = HitType::Hit;
	float healthDamage = 0.0f;
	float postureDamage = 0.0f;
	bool died = false;
	bool postureBroken = false;
	bool armored = false;	// ハイパーアーマーで受けた(typeはBlockだが、演出上は通常被弾として扱う)

	Math::Vector3 hitPos;
	Math::Vector3 hitNormal;  // 衝突法線(未加工)
	Math::Vector3 incomingDir; // 入射方向(正規化済み)

	// 演出用の幾何。取れない場合のフォールバックは裁定側で済ませる
	Math::Vector3 bodyNormal;  // 胴体被弾の法線(攻撃側向き)
	Math::Vector3 clashPos;    // 自武器上の衝突点(取れなければhitPos)
	Math::Vector3 clashNormal; // 武器同士の法線(取れなければbodyNormal)

	AttackVisualData visual;
	Handle<GameObject> attacker;
	Handle<GameObject> weaponObject;
};

namespace Events
{
	// 被弾が確定した通知。被弾側のローカルバスへ発行し、CombatFeedbackComponentが演出を生成する。
	struct HitOccurred : public Event
	{
		HitResolved resolved;
		Handle<GameObject> victim;
	};
}

// パリィ/ブロック/通常被弾の裁定。
inline HitOutcome ResolveHit(const HitJudgeState& state, const AttackDamageData& data)
{
	HitOutcome outcome;

	if (state.inParryWindow && data.isParryable) {
		outcome.type = HitType::Parry;
		outcome.attackerPostureDamage = data.parryPostureDamage;
		outcome.attackerRebounds = data.isReboundable;
		return outcome;
	}

	// パリィ不可の攻撃は猶予中でもブロックへ落ちる。ハイパーアーマーもダメージ処理はブロックと同じ。
	if (state.inParryWindow || state.guarding || state.hyperArmor) {
		outcome.type = HitType::Block;
		outcome.armored = state.hyperArmor && !state.guarding && !state.inParryWindow;
		outcome.healthDamage = data.damage * data.guardDamageRatio;
		outcome.postureDamage = data.postureDamage * data.guardPostureDamageRatio;
		return outcome;
	}

	outcome.type = HitType::Hit;
	outcome.healthDamage = data.damage;
	outcome.postureDamage = data.postureDamage;
	return outcome;
}
