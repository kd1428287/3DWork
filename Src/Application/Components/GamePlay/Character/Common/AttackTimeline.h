#pragma once
#include "Application/Definitions/Character/Common/CombatData.h"
#include "Application/Definitions/Character/Common/CombatState.h"

// 攻撃の局面。数値はEnemyStateAttackのPhaseIndex()と同じ並び。
enum class AttackPhase { None, Charge, Windup, Active, Recovery };

// Tick()で起きた局面の遷移。1回のTickで起きるのは最大1つ。
enum class AttackTimelineEvent { None, ActiveBegan, RecoveryBegan, Finished };

// 1回のTick()の結果。phase/previous/currentは遷移前の値(遷移の直前に行う処理に使う)。
struct AttackTick
{
	AttackPhase phase = AttackPhase::None;
	float previous = 0.0f;
	float current = 0.0f;
	AttackTimelineEvent event = AttackTimelineEvent::None;
};

// 敵味方共通の攻撃進行(Charge→Windup→Active→Recovery)。時間だけを扱い、コンポーネントは触らない。
// 各局面で何をするかは、StateAttack(Player)/EnemyStateAttack(Enemy)が遷移の結果を見て決める。
class AttackTimeline
{
public:
	// 開始する。溜めが有効ならCharge、無ければWindupから。時間は進めない。
	AttackPhase Start(const AttackData& data)
	{
		data_ = &data;
		elapsed_ = 0.0f;
		phase_ = data.chargeData.isEnabled ? AttackPhase::Charge : AttackPhase::Windup;
		return phase_;
	}

	void Reset()
	{
		data_ = nullptr;
		phase_ = AttackPhase::None;
		elapsed_ = 0.0f;
	}

	// 時間を進める。Chargeは経過だけ進め、解放は呼び出し側が決める(IsChargeComplete/ReleaseCharge)。
	// Finishedは遷移ではなく通知で、局面と経過はRecoveryのまま残す。
	AttackTick Tick(float deltaTime)
	{
		AttackTick tick;
		tick.phase = phase_;
		tick.previous = elapsed_;
		if (data_ == nullptr || phase_ == AttackPhase::None) return tick;

		elapsed_ += deltaTime;
		tick.current = elapsed_;

		const AttackPhaseData& phase = data_->phaseData;
		switch (phase_) {
		case AttackPhase::Windup:
			if (elapsed_ >= phase.windup.duration) {
				phase_ = AttackPhase::Active;
				elapsed_ = 0.0f;
				tick.event = AttackTimelineEvent::ActiveBegan;
			}
			break;
		case AttackPhase::Active:
			if (elapsed_ >= phase.active.duration) {
				phase_ = AttackPhase::Recovery;
				elapsed_ = 0.0f;
				tick.event = AttackTimelineEvent::RecoveryBegan;
			}
			break;
		case AttackPhase::Recovery:
			if (elapsed_ >= phase.recovery.duration) tick.event = AttackTimelineEvent::Finished;
			break;
		default:
			break;
		}
		return tick;
	}

	// 溜めが時間で完了したか(入力で離した場合の判定は呼び出し側)。
	bool IsChargeComplete() const
	{
		return phase_ == AttackPhase::Charge && data_ != nullptr && elapsed_ >= data_->chargeData.chargeTime;
	}

	// 溜めを解放してWindupへ進める。
	void ReleaseCharge()
	{
		if (phase_ != AttackPhase::Charge) return;
		phase_ = AttackPhase::Windup;
		elapsed_ = 0.0f;
	}

	AttackPhase GetPhase() const { return phase_; }
	float GetElapsed() const { return elapsed_; }
	const AttackData* GetData() const { return data_; }

private:
	const AttackData* data_ = nullptr;
	AttackPhase phase_ = AttackPhase::None;
	float elapsed_ = 0.0f;
};

inline CombatState ToCombatState(AttackPhase phase)
{
	switch (phase) {
	case AttackPhase::Charge: return CombatState::AttackCharge;
	case AttackPhase::Windup: return CombatState::AttackWindup;
	case AttackPhase::Active: return CombatState::AttackActive;
	case AttackPhase::Recovery: return CombatState::AttackRecovery;
	default: return CombatState::None;
	}
}
