#include "EnemyAttackExecutor.h"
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

void EnemyAttackExecutor::Start(const EnemyAttackDefinition& def, float deltaTime, uint32_t ticketId)
{
	slot_.Begin(ticketId);
	StartAttack(&def);
	Advance(deltaTime);
}

void EnemyAttackExecutor::Tick(float deltaTime)
{
	if (phase_ == Phase::NotStarted) return;
	Advance(deltaTime);
}

void EnemyAttackExecutor::Abort()
{
	if (phase_ == Phase::NotStarted) return;
	Finish(ActionResult::Interrupted);
}

void EnemyAttackExecutor::SetPhase(Phase phase)
{
	phase_ = phase;
	EnemyTrace::Write(&owner_, "PHASE attack %s", PhaseName(static_cast<int>(phase)));
}

void EnemyAttackExecutor::Advance(float deltaTime)
{
	elapsed_ += deltaTime;

	const AttackPhaseData& phaseData = current_->attackData.phaseData;
	switch (phase_) {
	case Phase::Charge:
		if (elapsed_ >= current_->attackData.chargeData.chargeTime) BeginWindup();
		break;

	case Phase::Windup:
		// 判定発生のleadTime前に、予備動作エフェクトを1回だけ出す
		if (!telegraphFired_ && current_->telegraph.type != TelegraphType::None &&
			elapsed_ >= windupDuration_ - current_->telegraph.leadTime) {
			telegraphFired_ = true;
			// Windup終了ちょうどに収束しきるよう、残り時間を渡す
			owner_.PlayTelegraphEffect(current_->telegraph, std::max(windupDuration_ - elapsed_, 0.016f));
		}
		if (elapsed_ >= windupDuration_) {
			SetPhase(Phase::Active);
			elapsed_ = 0.0f;
			owner_.FinishTelegraphEffect();
			owner_.ApplyAttackData(current_->attackData);
			owner_.SetWeaponHitBoxEnabled(current_->attackData.weaponSlots, true);
			owner_.SetWeaponTrailEmitting(current_->attackData.weaponSlots, true);
			owner_.PlayAnimation(current_->attackData.phaseData.active);
			owner_.PlayAttackSwingSE();
			FireSpawns(-1.0f, 0.0f);
		}
		break;

	case Phase::Active:
		FireSpawns(elapsed_ - deltaTime, elapsed_);
		if (elapsed_ >= phaseData.active.duration) {
			SetPhase(Phase::Recovery);
			elapsed_ = 0.0f;
			owner_.SetWeaponHitBoxEnabled(current_->attackData.weaponSlots, false);
			owner_.SetWeaponTrailEmitting(current_->attackData.weaponSlots, false);
			owner_.SetWeaponWindEmitting(current_->attackData.weaponSlots, false, "");
			owner_.PlayAnimation(current_->attackData.phaseData.recovery);
			owner_.SetAttackCommitted(false);	// 隙は怯み有効
			owner_.SetVulnerable(true);
		}
		break;

	case Phase::Recovery:
		if (TryChainCombo()) break;	// 次の段のWindupへ
		if (elapsed_ >= phaseData.recovery.duration) {
			Finish(ActionResult::Completed);
			return;
		}
		break;

	default:
		break;
	}

	UpdateFacing();
}

// (previous, current]に発生時刻がある生成を出す。Activeより後の指定は終了時に出す。
void EnemyAttackExecutor::FireSpawns(float previous, float current)
{
	const AttackData& data = current_->attackData;
	for (const AttackSpawnData& spawn : data.spawns) {
		const float time = std::min(spawn.time, data.phaseData.active.duration);
		if (time > previous && time <= current) owner_.SpawnAttackObject(spawn, data);
	}
}

// Charge/Windup/Activeのturn速度が正なら追従し、それ以外(0以下、Recovery)は解除する。
void EnemyAttackExecutor::UpdateFacing() const
{
	float turnSpeed = 0.0f;
	if (phase_ == Phase::Charge || phase_ == Phase::Windup) turnSpeed = current_->facing.windupTurnSpeed;
	else if (phase_ == Phase::Active) turnSpeed = current_->facing.activeTurnSpeed;

	if (turnSpeed > 0.0f) {
		owner_.FaceTargetSmoothly(owner_.GetTargetPositionOrSelf(), turnSpeed);
	}
	else {
		owner_.StopFacingTarget();
	}
}

// 技の開始(最初の技・コンボの次の段で共用)。溜めが有効ならChargeから、無ければWindupから始める。
void EnemyAttackExecutor::StartAttack(const EnemyAttackDefinition* def)
{
	current_ = def;
	comboChecked_ = false;
	windupDuration_ = def->attackData.phaseData.windup.duration;

	owner_.StopMovement();
	// 追従しない技だけ、ここで一度瞬時に正対する
	if (def->facing.windupTurnSpeed <= 0.0f) {
		owner_.FaceHorizontalTarget(owner_.GetTargetPositionOrSelf());
	}
	owner_.SetAttackCommitted(true);

	const AttackChargeData& charge = def->attackData.chargeData;
	if (charge.isEnabled) {
		SetPhase(Phase::Charge);
		elapsed_ = 0.0f;
		telegraphFired_ = false;
		owner_.PlayAnimation(charge.clip);
		owner_.SetInterruptible(def->isInterruptible);
		return;
	}
	BeginWindup();
}

void EnemyAttackExecutor::BeginWindup()
{
	SetPhase(Phase::Windup);
	elapsed_ = 0.0f;
	telegraphFired_ = false;
	owner_.SetInterruptible(false);
	owner_.PlayAnimation(current_->attackData.phaseData.windup);
	owner_.SetWeaponWindEmitting(current_->attackData.weaponSlots, true, current_->attackData.visualData.windPreset);
}

// キャンセル開始に達したら1回だけリンクを判定し、繋がれば次の段を始める。
bool EnemyAttackExecutor::TryChainCombo()
{
	const AttackData& data = current_->attackData;
	if (comboChecked_ || current_->comboLinks.empty() || comboPolicy_ == nullptr) return false;
	if (elapsed_ < std::min(data.cancelData.recoveryAttackCancelStart, data.phaseData.recovery.duration)) return false;

	comboChecked_ = true;
	const EnemyAttackDefinition* next = owner_.GetData().FindAttack(comboPolicy_->ResolveComboNext(current_->id));
	if (next == nullptr) return false;

	owner_.SetVulnerable(false);	// 中間段の隙は閉じる
	StartAttack(next);
	return true;
}

void EnemyAttackExecutor::Finish(ActionResult result)
{
	// Windup中断時にエフェクトを残さない
	if (telegraphFired_) owner_.StopTelegraphEffect();
	telegraphFired_ = false;

	if (current_ != nullptr) {
		const auto& slots = current_->attackData.weaponSlots;

		// Active中の中断では、HitBoxを有効なまま残さない
		if (phase_ == Phase::Active) {
			owner_.SetWeaponHitBoxEnabled(slots, false);
			owner_.SetWeaponTrailEmitting(slots, false);
		}
		// 風はWindupから出すため、Windup/Active中の中断で止める
		if (phase_ == Phase::Windup || phase_ == Phase::Active) {
			owner_.SetWeaponWindEmitting(slots, false, "");
		}
	}

	if (phase_ == Phase::Recovery) owner_.SetVulnerable(false);
	if (phase_ != Phase::NotStarted) owner_.StopFacingTarget();

	owner_.SetAttackCommitted(false);
	owner_.SetInterruptible(false);

	phase_ = Phase::NotStarted;
	elapsed_ = 0.0f;
	current_ = nullptr;

	slot_.Finish(result);
	EnemyTrace::Write(&owner_, "RESULT attack ticket=%u %s", slot_.id,
		result == ActionResult::Completed ? "Completed" : "Interrupted");
}
