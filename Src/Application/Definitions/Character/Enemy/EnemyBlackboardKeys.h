
#pragma once

// EnemyJudge::GetBlackboard()に書き込まれる、敵の動的な実行時状態のキー名一覧。
// EnemyJudgeData(敵の静的パラメータ)と対になる、判断層が見る動的状態のスキーマ。
namespace EnemyBlackboardKeys
{
	// bool。索敵のヒステリシス込みで「今ターゲットを捕捉しているか」。
	// EnemyJudge::Sense()が毎フレーム書き込む。
	constexpr const char* HasTarget = "HasTarget";

	// float。ターゲットまでの距離。HasTarget==falseの間は意味を持たない
	// 値(未捕捉時はFLT_MAX相当)になりうるため、呼び出し側は必ず
	// HasTargetを併せて確認すること。EnemyJudge::Sense()が毎フレーム書き込む。
	constexpr const char* DistanceToTarget = "DistanceToTarget";

	// bool。攻撃のインターバル中(EnemyJudgeData::attackIntervalDuration等)で、
	// 新たな攻撃を選択できない状態かどうか。EnemyJudge::Tick()が毎フレーム書き込む。
	constexpr const char* IsAttackOnCooldown = "IsAttackOnCooldown";

	// bool。新たな攻撃を始めてよいか(初期値true)。AttackPermissionChangedで切り替わり、
	// EnemyJudge::Tick()がIJudgeSensors経由で毎フレーム写す。
	constexpr const char* IsAttackAllowed = "IsAttackAllowed";

	// bool。現在のターゲットが、いずれかの攻撃(EnemyJudgeData::attacks)の
	// 間合い内にいるか。EnemyJudge::Sense()が毎フレーム書き込む。
	constexpr const char* IsTargetInAttackRange = "IsTargetInAttackRange";

	// bool。ターゲットがgapCloserAttacksのいずれかの間合い内にいるか。
	// EnemyJudge::Sense()が毎フレーム書き込む。
	constexpr const char* IsTargetInGapCloserRange = "IsTargetInGapCloserRange";

	// bool。割り込み演出(被弾リアクション/大スタン/パリィ/咆哮等)が保留中か。
	// 保留の実体はEnemyReactionQueue(ホスト側)で、EnemyJudge::Tick()が
	// IJudgeSensors::PendingReaction()から毎フレーム写す。
	constexpr const char* HasPendingReaction = "HasPendingReaction";

	// bool。崩れ(Broken)/致命中か。EnemyStatusController::OnStateChanged()が書き込む。
	constexpr const char* IsBroken = "IsBroken";
}
