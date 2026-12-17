
#pragma once

#include "../Common/CombatData.h"
#include "../Common/CharacterDefinitionCommon.h"
#include "Application/Components/GamePlay/Character/Common/CharacterInputBufferComponent.h"

// ============================================================
// PlayerStatusController / PlayerInputComponent 双方から参照される
// 型をまとめた共有ヘッダ。
// ============================================================

enum class MovementState
{
	Stand = 0,
	Walk,
	Run,
};

enum class CombatState
{
	None = 0,
	AttackCharge,
	AttackWindup,
	AttackActive,
	AttackRecovery,
	Evade,
	EvadeRecovery,
	Guard,
	StaggerSmall,
	StaggerLarge,
	Dead,
	Fatality,
};



// 先行入力として覚えておくコマンド。
enum class ActionCommand
{
	Attack,
	Evade,
	Guard,
	ChargeAttack, // Attack+Guard同時押しで溜め開始→離して発射する技のエントリ用
};

// Player用の入力バッファコンポーネントの具体化。
using PlayerActionBufferComponent = CharacterInputBufferComponent<ActionCommand>;


// --- 前後左右4方向の分類 -----------------------------------------
// Evade(回避)専用。
enum class EvadeDirection
{
	Forward = 0,
	Backward,
	Left,
	Right,
};

inline EvadeDirection ClassifyEvadeDirection(const Math::Vector3& forward, const Math::Vector3& inputDir)
{
	if (inputDir.LengthSquared() <= kDirectionEpsilon) {
		return EvadeDirection::Forward;
	}

	const float angle = ComputeHorizontalAngleTo(forward, inputDir);
	const float absAngle = std::abs(angle);

	constexpr float kQuarter = static_cast<float>(M_PI) / 4.0f;
	constexpr float kThreeQuarter = static_cast<float>(M_PI) * 3.0f / 4.0f;
	if (absAngle <= kQuarter)      return EvadeDirection::Forward;
	if (absAngle >= kThreeQuarter) return EvadeDirection::Backward;
	return (angle > 0.0f) ? EvadeDirection::Right : EvadeDirection::Left;
}

// --- 前後左右8方向の分類 -----------------------------------------
// ロックオン中のWalk(歩行)専用。向き(facing)は固定されたまま、入力方向が
// その固定向きに対してどちらかを45度刻みの8方向で分類する。
enum class Direction8
{
	Forward = 0,
	ForwardRight,
	Right,
	BackwardRight,
	Backward,
	BackwardLeft,
	Left,
	ForwardLeft,
};

inline Direction8 ClassifyDirection8(const Math::Vector3& forward, const Math::Vector3& inputDir)
{
	if (inputDir.LengthSquared() <= kDirectionEpsilon) {
		return Direction8::Forward;
	}

	const float angle = ComputeHorizontalAngleTo(forward, inputDir);
	constexpr float kSector = static_cast<float>(M_PI) / 4.0f;
	constexpr float kHalfSector = kSector / 2.0f;

	float normalized = angle;
	if (normalized < 0.0f) normalized += 2.0f * static_cast<float>(M_PI);
	const int sector = static_cast<int>((normalized + kHalfSector) / kSector) % 8;

	switch (sector) {
	case 0: return Direction8::Forward;
	case 1: return Direction8::ForwardRight;
	case 2: return Direction8::Right;
	case 3: return Direction8::BackwardRight;
	case 4: return Direction8::Backward;
	case 5: return Direction8::BackwardLeft;
	case 6: return Direction8::Left;
	case 7: return Direction8::ForwardLeft;
	default: return Direction8::Forward;
	}
}

// --- ターン(その場方向転換)の分類 -----------------------------------
// 非ロックオン中、Standから動き出す瞬間に「現在の向き→入力方向」への
// 回転が大きい場合、90度/180度の専用ターンアニメーションを挟む。
enum class TurnDirection
{
	None = 0,
	Left90,
	Right90,
	Left180,
	Right180,
};

inline TurnDirection ClassifyTurnDirection(const Math::Vector3& forward, const Math::Vector3& inputDir)
{
	if (inputDir.LengthSquared() <= kDirectionEpsilon) {
		return TurnDirection::None;
	}

	const float angle = ComputeHorizontalAngleTo(forward, inputDir);
	const float absAngle = std::abs(angle);

	constexpr float kQuarter = static_cast<float>(M_PI) / 4.0f;
	constexpr float kThreeQuarter = static_cast<float>(M_PI) * 3.0f / 4.0f;

	if (absAngle <= kQuarter) return TurnDirection::None;

	const bool isRight = (angle > 0.0f);
	if (absAngle >= kThreeQuarter) return isRight ? TurnDirection::Right180 : TurnDirection::Left180;
	return isRight ? TurnDirection::Right90 : TurnDirection::Left90;
}

// このコンボ内での「次の技」候補1件分。
struct ComboLink
{
	// この入力コマンドが来たときにこのリンクを辿る候補になる。
	ActionCommand requiredCommand = ActionCommand::Attack;

	// 同じ入力のLinkが複数ある場合は、値が小さい方から判定する。
	int priority = 0;

	// 繋がる先の攻撃id(PlayerAttackDefinition::id)。存在しないidを
	// 指定した場合はPlayerAttackTable::Validate()で検出する。
	std::string nextAttackId;
};

// Player用の1技分のデータ。
struct PlayerAttackDefinition
{
	std::string id; // PlayerAttackTable内でユニークな識別子

	AttackData attack; // 汎用の攻撃データ(CombatData.h、Enemyと共通)

	// Recovery中の入力で遷移する候補。空ならコンボ終了。
	std::vector<ComboLink> comboLinks;

	// 非コンボ中にこの技を出す入力。
	// std::nulloptならcomboLinks経由でのみ出る。
	std::optional<ActionCommand> entryCommand = ActionCommand::Attack;
};

// 全攻撃データの一覧。現在の攻撃はidで追跡する。
struct PlayerAttackTable
{
	std::vector<PlayerAttackDefinition> attacks;

	const PlayerAttackDefinition* Find(const std::string& id) const
	{
		auto it = std::find_if(attacks.begin(), attacks.end(),
			[&](const PlayerAttackDefinition& a) { return a.id == id; });
		return it != attacks.end() ? &*it : nullptr;
	}

	// id重複・comboLinksのリンク先不在・entryCommandの重複が無いかを
	// チェックする(デバッグビルドでのassert等、テーブル構築直後に
	// 呼ぶ想定)。falseの場合、テーブルの定義側に不整合がある。
	bool Validate() const
	{
		for (size_t i = 0; i < attacks.size(); ++i) {
			for (size_t j = i + 1; j < attacks.size(); ++j) {
				if (attacks[i].id == attacks[j].id) return false;
			}
			for (const ComboLink& link : attacks[i].comboLinks) {
				if (Find(link.nextAttackId) == nullptr) return false;
			}
		}
		return true;
	}
};

// --- 回避1回分のデータ全体 -----------------------------------------
struct EvadeData
{
	float activeDuration = 0.25f;
	float recoveryDuration = 0.15f;
	float justWindowStart = 0.05f;
	float justWindowEnd = 0.15f;
	float evadeDistance = 3.0f;
	Math::Vector3 evadeDirection = Math::Vector3::Zero;
	bool useRootMotion = false;
	std::string se; // 回避開始時のSE。空なら鳴らさない

	std::string animationNameForward = "APose_Slide_F";
	std::string animationNameBackward = "APose_Slide_B";
	std::string animationNameLeft = "APose_Slide_L";
	std::string animationNameRight = "APose_Slide_R";

	const std::string& GetAnimationName(EvadeDirection dir) const
	{
		switch (dir) {
		case EvadeDirection::Backward: return animationNameBackward;
		case EvadeDirection::Left:     return animationNameLeft;
		case EvadeDirection::Right:    return animationNameRight;
		case EvadeDirection::Forward:
		default:                       return animationNameForward;
		}
	}
};

// --- 移動(Walk/Run)の動き出し/継続/止まり際 3フェーズ分のアニメーション ---
struct MovementPhaseClips
{
	std::string startAnimationName;
	float startDuration = 0.15f;
	bool startUseRootMotion = true;
	std::string loopAnimationName;
	std::string endAnimationName;
	float endDuration = 0.15f;
	bool endUseRootMotion = true;
};

// ロックオン中の8方向歩き(Loopのみ)。
struct WalkLockedAnimationSet
{
	std::string forward;
	std::string forwardRight;
	std::string right;
	std::string backwardRight;
	std::string backward;
	std::string backwardLeft;
	std::string left;
	std::string forwardLeft;

	const std::string& Get(Direction8 dir) const
	{
		switch (dir) {
		case Direction8::ForwardRight:  return forwardRight;
		case Direction8::Right:         return right;
		case Direction8::BackwardRight: return backwardRight;
		case Direction8::Backward:      return backward;
		case Direction8::BackwardLeft:  return backwardLeft;
		case Direction8::Left:          return left;
		case Direction8::ForwardLeft:   return forwardLeft;
		case Direction8::Forward:
		default:                        return forward;
		}
	}
};

// forward: 非ロックオン中の前進(Start/Loop/End)
// locked:  ロックオン中の8方向(Loopのみ)
struct WalkAnimationSet
{
	MovementPhaseClips forward;
	WalkLockedAnimationSet locked;
};

// その場ターン(90度/180度、左右)のアニメーション。
struct TurnAnimationSet
{
	MotionClipData left90;
	MotionClipData right90;
	MotionClipData left180;
	MotionClipData right180;
};

// --- ガード1回分のデータ全体 -----------------------------------------
struct GuardData
{
	float justWindowDuration = 0.55f;

	std::string loopAnimationName = "DefenseL_Loop_Root";
	std::string raiseSE = "Asset/Sounds/Game/Kamae.wav"; // 構え開始時のSE

	MotionClipData start;
	MotionClipData loop;
	MotionClipData parry;
	MotionClipData hit;
	MotionClipData end;

	// Guard中のルートモーション移動量の倍率。1.0で抑制なし。
	float rootMotionScale = 1.0f;
};

// --- スタン(被弾リアクション)のデータ全体 -----------------------------
// 1本のクリップをフレーム範囲でReaction/Recoveryに分けて再生する。
// スタン時間は食らった側で決める。
struct StaggerPhaseData
{
	std::string animationName; // Reaction/Recovery共通の1本のクリップ
	bool useRootMotion = false;
	float rootMotionScale = 1.0f;

	int reactionStartFrame = 0;
	int reactionEndFrame = 0;     // ここまでがReaction(Recoveryはこの続きから再生する)
	float reactionBlendDuration = 0.1f; // Reaction開始時(直前の別アニメーションからの遷移)のブレンド秒数
	float reactionDuration = 0.4f;      // Reaction区間の再生秒数。アニメ速度のスケーリングと終了判定に使う

	int recoveryEndFrame = 0;     // ここまでがRecovery(クリップ末尾)
	float recoveryDuration = 0.15f;     // Recovery区間の再生秒数。アニメ速度のスケーリングと
	// フェーズ終了判定の両方に使う(AttackDataの各phaseと同じ扱い)
	float recoveryBlendDuration = 0.0f; // Recovery開始時(同一クリップの続き)のブレンド秒数。基本0でよい
	float recoveryEvadeCancelStart = 0.05f; // Recovery開始から何秒でEvade/Moveキャンセル可能か
};

struct StaggerData
{
	StaggerPhaseData staggerSmall;
	StaggerPhaseData staggerLarge = { .reactionDuration = 0.6f }; // 大スタンの既定は小より長め
};

// --- チャージ攻撃の溜めデータ ----------------------------------------
struct ChargeData
{
	std::string id = "";	//　チャージ攻撃のid
};

// --- 攻撃State共通の設定(技ごとのAttackDataとは別) ---
// 被弾/ガード/パリィのSEは攻撃側のAttackVisualData(SEName)で指定する。
struct AttackStateData
{
	std::string swingSE = "Asset/Sounds/Game/Kazakiri.wav"; // 攻撃判定発生時のSE
};

// --- 死亡Stateのデータ ---
struct DeadData
{
	std::string animationName = "Die11_Root";
	float animationDuration = 3.0f; // 再生秒数。終了後にシーン遷移を要求する
	std::string se;
};

// comboLinksの循環を検出するための上限段数(超えたらassert)。
constexpr int kMaxComboChainLength = 6;
