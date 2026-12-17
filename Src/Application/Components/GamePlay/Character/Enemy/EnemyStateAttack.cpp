#include "EnemyStateAttack.h"
#include <algorithm>
#include "EnemyTelegraphEffect.h"
#include "EnemyTrace.h"

namespace
{
	const char* PhaseName(AttackPhase phase)
	{
		static const char* kNames[] = { "NotStarted", "Charge", "Windup", "Active", "Recovery" };
		return kNames[static_cast<int>(phase)];
	}
}

void EnemyStateAttack::TracePhase(EnemyStateContext& c, AttackPhase phase) const
{
	EnemyTrace::Write(c.traceKey, "PHASE attack %s", PhaseName(phase));
}

void EnemyStateAttack::Enter(EnemyStateContext* c)
{
	StartAttack(*c, next_);
}

void EnemyStateAttack::Exit(EnemyStateContext* c)
{
	EnemyStateContext& owner = *c;

	// Windup中断時にエフェクトを残さない
	if (telegraphFired_) owner.telegraph->Stop();
	telegraphFired_ = false;

	const AttackPhase phase = timeline_.GetPhase();
	if (current_ != nullptr) {
		const auto& slots = current_->attackData.weaponSlots;

		// Active中の中断では、HitBoxを有効なまま残さない
		if (phase == AttackPhase::Active) {
			owner.SetWeaponHitBoxEnabled(slots, false);
			owner.SetWeaponTrailEmitting(slots, false);
		}
		// 風はWindupから出すため、Windup/Active中の中断で止める
		if (phase == AttackPhase::Windup || phase == AttackPhase::Active) {
			owner.SetWeaponWindEmitting(slots, false, "");
		}
	}

	if (phase == AttackPhase::Recovery) owner.SetVulnerable(false);
	if (phase != AttackPhase::None) owner.StopFacingTarget();

	owner.SetAttackCommitted(false);
	owner.SetInterruptible(false);

	timeline_.Reset();
	current_ = nullptr;

	// チケットの結果(自然終了=Completed、それ以外=Interrupted)
	const ActionResult result = owner.requester->LeaveResult();
	slot_.Finish(result);
	if (owner.requester->ShouldTraceLeave()) {
		EnemyTrace::Write(owner.traceKey, "RESULT attack ticket=%u %s", slot_.id,
			result == ActionResult::Completed ? "Completed" : "Interrupted");
	}
}

void EnemyStateAttack::Update(EnemyStateContext* cp, float deltaTime)
{
	EnemyStateContext& c = *cp;
	const AttackTick tick = timeline_.Tick(deltaTime);
	const AttackData& data = current_->attackData;

	switch (tick.phase) {
	case AttackPhase::Charge:
		if (timeline_.IsChargeComplete()) {
			timeline_.ReleaseCharge();
			BeginWindup(c);
		}
		break;

	case AttackPhase::Windup: {
		// 判定発生のleadTime前に、予備動作エフェクトを1回だけ出す
		const float windupDuration = data.phaseData.windup.duration;
		if (!telegraphFired_ && current_->telegraph.type != TelegraphType::None &&
			tick.current >= windupDuration - current_->telegraph.leadTime) {
			telegraphFired_ = true;
			// Windup終了ちょうどに収束しきるよう、残り時間を渡す
			c.telegraph->Play(current_->telegraph, std::max(windupDuration - tick.current, 0.016f));
		}
		if (tick.event == AttackTimelineEvent::ActiveBegan) {
			TracePhase(c, AttackPhase::Active);
			c.telegraph->Finish();
			c.ApplyAttackData(data);
			c.SetWeaponHitBoxEnabled(data.weaponSlots, true);
			c.SetWeaponTrailEmitting(data.weaponSlots, true);
			c.PlayAnimation(data.phaseData.active);
			c.PlayAttackSwingSE();
			FireSpawns(c, -1.0f, 0.0f);
		}
		break;
	}

	case AttackPhase::Active:
		FireSpawns(c, tick.previous, tick.current);
		if (tick.event == AttackTimelineEvent::RecoveryBegan) {
			TracePhase(c, AttackPhase::Recovery);
			c.SetWeaponHitBoxEnabled(data.weaponSlots, false);
			c.SetWeaponTrailEmitting(data.weaponSlots, false);
			c.SetWeaponWindEmitting(data.weaponSlots, false, "");
			c.PlayAnimation(data.phaseData.recovery);
			c.SetAttackCommitted(false);	// 隙は怯み有効
			c.SetVulnerable(true);
		}
		break;

	case AttackPhase::Recovery:
		if (TryChainCombo(c, tick.current)) break;	// 次の段のWindupへ
		if (tick.event == AttackTimelineEvent::Finished) {
			c.requester->ChangeStateToNone();	// 後始末はExit()で行う
			return;
		}
		break;

	default:
		break;
	}

	UpdateFacing(c);
}

// (previous, current]に発生時刻がある生成を出す。Activeより後の指定は終了時に出す。
void EnemyStateAttack::FireSpawns(EnemyStateContext& c, float previous, float current)
{
	const AttackData& data = current_->attackData;
	for (const AttackSpawnData& spawn : data.spawns) {
		const float time = std::min(spawn.time, data.phaseData.active.duration);
		if (time > previous && time <= current) c.SpawnAttackObject(spawn, data);
	}
}

// Charge/Windup/Activeのturn速度が正なら追従し、それ以外(0以下、Recovery)は解除する。
void EnemyStateAttack::UpdateFacing(EnemyStateContext& c) const
{
	const AttackPhase phase = timeline_.GetPhase();
	float turnSpeed = 0.0f;
	if (phase == AttackPhase::Charge || phase == AttackPhase::Windup) turnSpeed = current_->facing.windupTurnSpeed;
	else if (phase == AttackPhase::Active) turnSpeed = current_->facing.activeTurnSpeed;

	if (turnSpeed > 0.0f) {
		c.FaceTargetSmoothly(c.GetTargetPositionOrSelf(), turnSpeed);
	}
	else {
		c.StopFacingTarget();
	}
}

// 技の開始(最初の技・コンボの次の段で共用)。溜めが有効ならChargeから、無ければWindupから始める。
void EnemyStateAttack::StartAttack(EnemyStateContext& c, const EnemyAttackExecution* def)
{
	current_ = def;
	comboChecked_ = false;
	telegraphFired_ = false;

	c.StopMovement();
	// 追従しない技だけ、ここで一度瞬時に正対する
	if (def->facing.windupTurnSpeed <= 0.0f) {
		c.FaceHorizontalTarget(c.GetTargetPositionOrSelf());
	}
	c.SetAttackCommitted(true);

	if (timeline_.Start(def->attackData) == AttackPhase::Charge) {
		TracePhase(c, AttackPhase::Charge);
		c.PlayAnimation(def->attackData.chargeData.clip);
		c.SetInterruptible(def->isInterruptible);
		return;
	}
	BeginWindup(c);
}

void EnemyStateAttack::BeginWindup(EnemyStateContext& c)
{
	TracePhase(c, AttackPhase::Windup);
	telegraphFired_ = false;
	c.SetInterruptible(false);
	c.PlayAnimation(current_->attackData.phaseData.windup);
	c.SetWeaponWindEmitting(current_->attackData.weaponSlots, true, current_->attackData.visualData.windPreset);
}

// キャンセル開始に達したら1回だけリンクを判定し、繋がれば次の段を始める。
bool EnemyStateAttack::TryChainCombo(EnemyStateContext& c, float elapsed)
{
	const AttackData& data = current_->attackData;
	if (comboChecked_ || !current_->hasComboLinks || comboPolicy_ == nullptr) return false;
	if (elapsed < std::min(data.cancelData.recoveryAttackCancelStart, data.phaseData.recovery.duration)) return false;

	comboChecked_ = true;
	const EnemyAttackExecution* next = c.combat->FindAttack(comboPolicy_->ResolveComboNext(current_->id));
	if (next == nullptr) return false;

	c.SetVulnerable(false);	// 中間段の隙は閉じる
	StartAttack(c, next);
	return true;
}
