
#pragma once
#include <string>
#include "nlohmann/json.hpp"
#include "CharacterDefinitionCommon.h"

struct AttackChargeData
{
	bool isEnabled = false;
	float chargeTime = 1.0f;
	MotionClipData clip;           // 溜め中の構え(segmentsのHOLDも使える)
	std::string failedAttackId;    // プレイヤー用: 完了前に離したとき出す技(通常攻撃)
};

// 被弾側も得るデータ構造体
struct AttackDamageData
{
	float damage = 10.0f;				  // 基本ダメージ量
	float postureDamage = 20.0f;		  // 基本体幹ダメージ量
	float guardDamageRatio = 0.1f;		  // ガード時ダメージレシオ
	float guardPostureDamageRatio = 0.1f; // ガード時体幹ダメージレシオ
	float parryPostureDamage = 40.0f;	  // パリィされた場合の自身への体幹ダメージ
	bool  isParryable = true;			  // パリィ可能かどうか
	bool  isReboundable = true;			  // パリィ時怯むかどうか
	bool  canInterrupt = false;			  // 溜め中の中断可能な敵攻撃(isInterruptible)を中断できるか
};

// 攻撃がパリィされて弾かれた時の、攻撃側自身の反応。弾かれた時の中断などのフラグは、ここへ足す。
struct DeflectReaction
{
	// 攻撃側のBoneOffsetComponentの鎖名。空なら跳ね返さない。強さはimpulseへの倍率。
	std::string recoilChain = "";
	float recoilStrength = 1.0f;
};

// ヒット演出の既定値。標準の斬撃に近いヒットストップのみ。
inline nlohmann::json MakeDefaultHitFeedback()
{
	nlohmann::json item = nlohmann::json::object();
	item["type"] = "HitStop";
	item["duration"] = 0.05;

	nlohmann::json list = nlohmann::json::array();
	list.push_back(item);
	return list;
}

// 攻撃側が決める演出データ。ヒット時の演出と、弾かれた時の反応。
// ブロック/パリィ時の演出は被弾側のFeedbackコンポーネントが持つ。
struct AttackVisualData
{
	// ヒット時の演出アクションの配列(各要素は { type, 種類ごとの項目 })。違う攻撃だけ上書きする。
	nlohmann::json hitFeedback = MakeDefaultHitFeedback();

	DeflectReaction deflected;

	// 攻撃の軌跡トレイル名。空ならなし。
	std::string trailName;   // 軌跡の見た目定義名(空なら軌跡なし)
	std::string trailShape;  // 部位側に登録したbase/tipのキー(空/未登録ならDefault)
	// 攻撃部位にまとわせる風シェルのプリセット名。空なら風なし。
	std::string windPreset = "";
};

// 攻撃フェーズ管理データ
struct AttackPhaseData
{
	MotionClipData windup;   // 予備動作の区間と目標秒数
	MotionClipData active;   // 判定持続の区間と目標秒数
	MotionClipData recovery; // 硬直の区間と目標秒数
};

// モーション制御用データ
struct AttackMoveData
{
	float stepDistance = 0.85f;
	float stepDuration = 0.1f;
	float engageDistance = 1.2f;

	Math::Vector3 stepDirection = Math::Vector3::Zero;
};

// キャンセル制御用データ
struct AttackCancelData
{
	// Recoveryフェーズ内で、何秒から受け付け開始するか
	float recoveryMoveCancelStart = 0.15f;
	float recoveryEvadeCancelStart = 0.15f;
	float recoveryAttackCancelStart = 0.2f;
	float comboWindowAfterRecovery = 0.0f;
};

// 攻撃中に生成する、独立した攻撃判定(衝撃波・弾)
struct AttackSpawnData
{
	std::string prefab;          // PrefabCatalogのid
	float time = 0.0f;           // Activeフェーズ開始からの秒数
	std::string anchorSlot;      // 発生基準の武器スロット(空ならルート)
	Math::Vector3 offset = Math::Vector3::Zero; // 敵の向き基準
	std::string effectName;      // 発生位置に出すエフェクト(空ならなし)
};

// 攻撃行動全体のデータ構造体
struct AttackData
{
	AttackChargeData chargeData;
	AttackDamageData damageData;
	AttackVisualData visualData;
	AttackMoveData moveData;
	AttackPhaseData phaseData;
	AttackCancelData cancelData;

	// このAttackのActiveフェーズで有効化するWeaponSetComponent上のスロット名
	std::vector<std::string> weaponSlots = { "Main" };

	std::vector<AttackSpawnData> spawns;
};


