


#pragma once
#include <algorithm>
#include <cfloat>
#include <optional>
#include <unordered_set>
#include "../Common/CombatData.h"
#include "../Common/CharacterDefinitionCommon.h"
#include "../Common/FatalityData.h"

// ============================================================
// 敵1体分の挙動データ。敵種の違いは型ではなくデータの中身で表現する。
// ============================================================

// 攻撃中にターゲットへ向き直る速さ(攻撃ごとのデータ)。
// 値の単位はFacingDirectionComponent::rotationSpeedと同じ(毎秒の補間率。
// 大きいほど素早く向き直る)。Recoveryフェーズでは常に向き直らない
// (隙を晒している間は振り向かない)。
struct EnemyAttackFacingData
{
	// Windup中の向き直り速度。0以下なら開始時に一度だけ正対する。
	float windupTurnSpeed = 6.0f;

	// Active(判定発生中)に向き直る速さ。0なら追従しない
	// (判定が出る瞬間に向きを確定させ、横へ動けば避けられる)。
	float activeTurnSpeed = 0.0f;
};

// 予備動作エフェクトの警告種別(演出の色分け等の拡張用)。
enum class TelegraphType { None, Normal, Danger };

// 攻撃の予備動作エフェクト。Windup中、判定発生のleadTime前に1回だけ出す。
struct EnemyAttackTelegraphData
{
	// 既定はStarConvergeを出す。出したくない技はtype=Noneにする。
	TelegraphType type = TelegraphType::Normal;
	std::string effectName = "PreConverge";
	std::string anchorSlot;                   // 基準オブジェクトの武器スロット名("Main"等。空ならルート)
	Math::Vector3 offset = Math::Vector3(0.0f, 2.0f, 0.0f); // 基準位置からのオフセット(敵の向きで回転、メートル)
	float leadTime = 0.4f;                    // 判定発生の何秒前に出すか
};

// コンボの繋ぎ先。入力が無いので、間合いと確率で解決する。
struct EnemyComboLink
{
	std::string nextAttackId;
	float chance = 1.0f;			// 繋がる確率(0〜1)
	float minRange = 0.0f;			// 繋ぐ時点のターゲット距離の条件
	float maxRange = FLT_MAX;
	int priority = 0;				// 小さいほど優先
};

// 攻撃1種類分のデータ。共通の値はAttackData(CombatData.h)にあり、
// ここには敵の技選択で使う値だけを置く。
struct EnemyAttackDefinition
{
	std::string id;					// コンボの参照先。attacks/gapCloserAttacks横断で一意
	std::string name = "Attack";

	bool isEntry = true;			// falseならコンボ専用(単発の抽選候補にしない)
	std::vector<EnemyComboLink> comboLinks;
	float intervalAfter = -1.0f;	// 攻撃後インターバル。負ならEnemyAIData::attackIntervalDuration

	AttackData attackData;

	// 有効間合い[minRange, maxRange]。範囲外なら選択候補にならない。
	float minRange = 0.0f;
	float maxRange = 2.0f;

	float weight = 1.0f;	// 抽選重み

	bool isInterruptible = false;	// 溜め(chargeData)中に、canInterruptの攻撃で中断できるか

	// 攻撃中の向き制御(ターゲット追従の速さ)。
	EnemyAttackFacingData facing;

	// 予備動作エフェクト。
	EnemyAttackTelegraphData telegraph;
};

// 2つの技プール(attacks/gapCloserAttacks)を横断してidで技を探す。無ければnullptr。
inline const EnemyAttackDefinition* FindAttackInPools(const std::vector<EnemyAttackDefinition>& a,
	const std::vector<EnemyAttackDefinition>& b, const std::string& id)
{
	if (id.empty()) return nullptr;
	for (const auto* pool : { &a, &b }) {
		for (const auto& atk : *pool) if (atk.id == id) return &atk;
	}
	return nullptr;
}

// 2つの技プールのidの重複と、comboLinksの参照先不在を検出する。
inline bool ValidateAttackPools(const std::vector<EnemyAttackDefinition>& a, const std::vector<EnemyAttackDefinition>& b)
{
	std::unordered_set<std::string> ids;
	for (const auto* pool : { &a, &b }) {
		for (const auto& atk : *pool) {
			if (!atk.id.empty() && !ids.insert(atk.id).second) return false;
		}
	}
	for (const auto* pool : { &a, &b }) {
		for (const auto& atk : *pool) {
			for (const auto& link : atk.comboLinks) {
				if (FindAttackInPools(a, b, link.nextAttackId) == nullptr) return false;
			}
		}
	}
	return true;
}

// 移動ループのアニメーション名。全敵種で必須。
struct EnemyMovementAnimationData
{
	MotionClipData idle;
	MotionClipData walk;
	MotionClipData run;
};

// 反応の再生に使うoneShotAnimationsのキー。空にするとその反応は出さない。
// 優先度は反応の種類ごとにコード側で決まる(データでは変えない)。
struct EnemyReactionTable
{
	std::string hitReaction = "HitReaction";			// 通常被弾
	std::string bigStagger = "BigStagger";				// 体幹崩壊/溜めの中断(崩れ用の代替にも使う)
	std::string attackDeflected = "AttackDeflected";	// 自分の攻撃をパリィされた
	std::string getUp = "GetUp";						// 致命後の復活
	std::string dying = "Dying";						// 死亡
	std::string broken = "Broken";						// 崩れ中(ループ)
	std::string fatalized = "Fatalized";				// 被致命
};

struct EnemyAIData
{
	// attacks/gapCloserAttacksを横断してidで技を探す。無ければnullptr。
	const EnemyAttackDefinition* FindAttack(const std::string& id) const
	{
		return FindAttackInPools(attacks, gapCloserAttacks, id);
	}

	// idの重複と、comboLinksの参照先不在を検出する。
	bool ValidateAttacks() const { return ValidateAttackPools(attacks, gapCloserAttacks); }

	// 巡回ウェイポイント(ワールド座標、順番に巡回)。空ならその場で待機。
	std::vector<Math::Vector3> patrolPoints;

	float patrolSpeed = 1.5f;
	float chaseSpeed = 3.0f;

	// 各ウェイポイントで足を止める時間(秒)。「待機」フェーズの長さ。
	float idleDuration = 1.5f;

	// この距離以内にターゲットが入ったら追跡を開始する。
	float detectionRange = 30.0f;

	// この距離を超えたら追跡をやめる。
	// detectionRangeより大きくして、境界でのChase/Patrolの往復を防ぐ。
	float loseTargetRange = 9.0f;

	// ターゲットとの間合い。ここまで近づいたら停止する(後退はしない)。
	float maintainDistance = 3.0f;

	// 攻撃後、次の攻撃を選べるまでの秒数。インターバル中も移動はできる。
	float attackIntervalDuration = 0.0f;

	// 攻撃中(Recovery以外)のハイパーアーマー。falseなら攻撃中も被弾で怯む(雑魚向け)。
	bool hyperArmor = true;

	// 攻撃パターン。近接プール(間合い内で重み付き抽選)。
	std::vector<EnemyAttackDefinition> attacks;

	// 間合い詰め専用プール。近接プールの範囲外(遠距離)にいる時だけ
	// 選択候補になる、別枠の技セット(BTWeightedAttackAction参照)。
	std::vector<EnemyAttackDefinition> gapCloserAttacks;

	// 巡回/追跡/待機で使うループアニメーションの名前。
	EnemyMovementAnimationData movementAnimations;

	// 単発演出を名前で引くテーブル。敵種にない演出はキー自体を持たない。
	// 例: "HitReaction", "BigStagger", "AttackDeflected", "Roar", "Dying", "Broken", "Fatalized"
	std::unordered_map<std::string, MotionClipData> oneShotAnimations;

	// 反応とoneShotAnimationsのキーの対応。
	EnemyReactionTable reactionTable;

	// Dying演出の再生後、消滅するまでの秒数。
	float postDeathLingerSeconds = 1.0f;

	// 致命されない時の崩れ継続秒数。この時間で崩れから復帰する。
	float brokenDurationSeconds = 5.0f;

	// HP0の崩れがタイムアウトした時に戻すHPの割合(0〜1)。
	float brokenTimeoutHealRatio = 0.3f;

	// 致命演出の終了通知(FatalityFinished)が来ない時の保険タイムアウト(秒)。
	float fatalityTimeoutSeconds = 10.0f;

	// 致命のペアデータ。無い敵は致命できない。
	std::optional<FatalityData> fatality;

	// ルートモーション抽出に使うボーン名。
	std::string rootMotionBoneName = "mixamorig:Hips";
};


