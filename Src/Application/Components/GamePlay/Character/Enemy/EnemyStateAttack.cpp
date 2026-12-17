// EnemyStateAttack.cpp
#include "EnemyStateAttack.h"
#include <algorithm>
#include "EnemyAIController.h"
#include "EnemyTrace.h"

namespace
{
	const char* PhaseName(int phase)
	{
		static const char* kNames[] = { "NotStarted", "Charge", "Windup", "Active", "Recovery" };
		return kNames[phase];
	}
}

void EnemyStateAttack::Enter(EnemyAIController* c)
{
	StartAttack(*c, next_);
}

void EnemyStateAttack::Exit(EnemyAIController* c)
{
	EnemyAIController& owner = *c;

	// Windup中断時にエフェクトを残さない
	if (telegraphFired_) owner.Telegraph().Stop();
	telegraphFired_ = false;

	if (current_ != nullptr) {
		const auto& slots = current_->attackData.weaponSlots;

		// Active中の中断では、HitBoxを有効なまま残さない
		if (phase_ == Phase::Active) {
			owner.SetWeaponHitBoxEnabled(slots, false);
			owner.SetWeaponTrailEmitting(slots, false);
		}
		// 風はWindupから出すため、Windup/Active中の中断で止める
		if (phase_ == Phase::Windup || phase_ == Phase::Active) {
			owner.SetWeaponWindEmitting(slots, false, "");
		}
	}

	if (phase_ == Phase::Recovery) owner.SetVulnerable(false);
	if (phase_ != Phase::NotStarted) owner.StopFacingTarget();

	owner.SetAttackCommitted(false);
	owner.SetInterruptible(false);

	phase_ = Phase::NotStarted;
	elapsed_ = 0.0f;
	current_ = nullptr;

	// チケットの結果(自然終了=Completed、それ以外=Interrupted)
	const ActionResult result = owner.LeaveResult();
	slot_.Finish(result);
	if (owner.ShouldTraceLeave()) {
		EnemyTrace::Write(&owner, "RESULT attack ticket=%u %s", slot_.id,
			result == ActionResult::Completed ? "Completed" : "Interrupted");
	}
}

void EnemyStateAttack::SetPhase(EnemyAIController& c, Phase phase)
{
	phase_ = phase;
	EnemyTrace::Write(&c, "PHASE attack %s", PhaseName(static_cast<int>(phase)));
}

void EnemyStateAttack::Update(EnemyAIController* cp, float deltaTime)
{
	EnemyAIController& c = *cp;
	elapsed_ += deltaTime;

	const AttackPhaseData& phaseData = current_->attackData.phaseData;
	switch (phase_) {
	case Phase::Charge:
		if (elapsed_ >= current_->attackData.chargeData.chargeTime) BeginWindup(c);
		break;

	case Phase::Windup:
		// 判定発生のleadTime前に、予備動作エフェクトを1回だけ出す
		if (!telegraphFired_ && current_->telegraph.type != TelegraphType::None &&
			elapsed_ >= windupDuration_ - current_->telegraph.leadTime) {
			telegraphFired_ = true;
			// Windup終了ちょうどに収束しきるよう、残り時間を渡す
			c.Telegraph().Play(current_->telegraph, std::max(windupDuration_ - elapsed_, 0.016f));
		}
		if (elapsed_ >= windupDuration_) {
			SetPhase(c, Phase::Active);
			elapsed_ = 0.0f;
			c.Telegraph().Finish();
			c.ApplyAttackData(current_->attackData);
			c.SetWeaponHitBoxEnabled(current_->attackData.weaponSlots, true);
			c.SetWeaponTrailEmitting(current_->attackData.weaponSlots, true);
			c.PlayAnimation(current_->attackData.phaseData.active);
			c.PlayAttackSwingSE();
			FireSpawns(c, -1.0f, 0.0f);
		}
		break;

	case Phase::Active:
		FireSpawns(c, elapsed_ - deltaTime, elapsed_);
		if (elapsed_ >= phaseData.active.duration) {
			SetPhase(c, Phase::Recovery);
			elapsed_ = 0.0f;
			c.SetWeaponHitBoxEnabled(current_->attackData.weaponSlots, false);
			c.SetWeaponTrailEmitting(current_->attackData.weaponSlots, false);
			c.SetWeaponWindEmitting(current_->attackData.weaponSlots, false, "");
			c.PlayAnimation(current_->attackData.phaseData.recovery);
			c.SetAttackCommitted(false);	// 隙は怯み有効
			c.SetVulnerable(true);
		}
		break;

	case Phase::Recovery:
		if (TryChainCombo(c)) break;	// 次の段のWindupへ
		if (elapsed_ >= phaseData.recovery.duration) {
			c.ChangeStateToNone();	// 後始末はExit()で行う
			return;
		}
		break;

	default:
		break;
	}

	UpdateFacing(c);
}

// (previous, current]に発生時刻がある生成を出す。Activeより後の指定は終了時に出す。
void EnemyStateAttack::FireSpawns(EnemyAIController& c, float previous, float current)
{
	const AttackData& data = current_->attackData;
	for (const AttackSpawnData& spawn : data.spawns) {
		const float time = std::min(spawn.time, data.phaseData.active.duration);
		if (time > previous && time <= current) c.SpawnAttackObject(spawn, data);
	}
}

// Charge/Windup/Activeのturn速度が正なら追従し、それ以外(0以下、Recovery)は解除する。
void EnemyStateAttack::UpdateFacing(EnemyAIController& c) const
{
	float turnSpeed = 0.0f;
	if (phase_ == Phase::Charge || phase_ == Phase::Windup) turnSpeed = current_->facing.windupTurnSpeed;
	else if (phase_ == Phase::Active) turnSpeed = current_->facing.activeTurnSpeed;

	if (turnSpeed > 0.0f) {
		c.FaceTargetSmoothly(c.GetTargetPositionOrSelf(), turnSpeed);
	}
	else {
		c.StopFacingTarget();
	}
}

// 技の開始(最初の技・コンボの次の段で共用)。溜めが有効ならChargeから、無ければWindupから始める。
void EnemyStateAttack::StartAttack(EnemyAIController& c, const EnemyAttackDefinition* def)
{
	current_ = def;
	comboChecked_ = false;
	windupDuration_ = def->attackData.phaseData.windup.duration;

	c.StopMovement();
	// 追従しない技だけ、ここで一度瞬時に正対する
	if (def->facing.windupTurnSpeed <= 0.0f) {
		c.FaceHorizontalTarget(c.GetTargetPositionOrSelf());
	}
	c.SetAttackCommitted(true);

	const AttackChargeData& charge = def->attackData.chargeData;
	if (charge.isEnabled) {
		SetPhase(c, Phase::Charge);
		elapsed_ = 0.0f;
		telegraphFired_ = false;
		c.PlayAnimation(charge.clip);
		c.SetInterruptible(def->isInterruptible);
		return;
	}
	BeginWindup(c);
}

void EnemyStateAttack::BeginWindup(EnemyAIController& c)
{
	SetPhase(c, Phase::Windup);
	elapsed_ = 0.0f;
	telegraphFired_ = false;
	c.SetInterruptible(false);
	c.PlayAnimation(current_->attackData.phaseData.windup);
	c.SetWeaponWindEmitting(current_->attackData.weaponSlots, true, current_->attackData.visualData.windPreset);
}

// キャンセル開始に達したら1回だけリンクを判定し、繋がれば次の段を始める。
bool EnemyStateAttack::TryChainCombo(EnemyAIController& c)
{
	const AttackData& data = current_->attackData;
	if (comboChecked_ || current_->comboLinks.empty() || comboPolicy_ == nullptr) return false;
	if (elapsed_ < std::min(data.cancelData.recoveryAttackCancelStart, data.phaseData.recovery.duration)) return false;

	comboChecked_ = true;
	const EnemyAttackDefinition* next = c.GetData().FindAttack(comboPolicy_->ResolveComboNext(current_->id));
	if (next == nullptr) return false;

	c.SetVulnerable(false);	// 中間段の隙は閉じる
	StartAttack(c, next);
	return true;
}
