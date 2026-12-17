#include "EnemyStateBroken.h"
#include "EnemyTelegraphEffect.h"
#include "EnemyTrace.h"
#include "Application/Definitions/Character/Enemy/EnemyCombatBehaviorDefinition.h"
#include "../Common/PostureComponent.h"
#include "../Common/WeaponSetComponent.h"

void EnemyStateBroken::Enter(EnemyStateContext* c)
{
	elapsed_ = 0.0f;

	// 致命の中断からの復帰。時間だけ引き継ぐ(体幹ロックなどは崩れ中のまま)。
	if (resume_) {
		resume_ = false;
		timer_ = resumeRemaining_;
		turnTimer_ = 0.0f;
		return;
	}

	EnemyTrace::Write(c->traceKey, "BROKEN byHealth=%d", byHealth_ ? 1 : 0);
	timer_ = c->combat->brokenDurationSeconds;

	// 攻撃/反応のExit()は遷移で済んでいる。残る副作用をここで止める。
	c->StopMovement();
	c->StopFacingTarget();
	c->telegraph->Stop();
	c->StopWeaponWind();
	if (c->weaponSet != nullptr) c->weaponSet->StopAllAttacks();	// 判定とTrailが残らないように
	c->isVulnerable = true;	// ハイパーアーマー解除
	c->isInterruptible = false;
	if (c->posture != nullptr) c->posture->StopRegenPosture();

	// 致命できる敵は、崩れに入った直後にプレイヤーへ正対し、その後は向きを固定する
	// (致命の位置合わせが敵の向きを基準にするため、向きを毎回揃える)
	turnTimer_ = 0.0f;
	const auto& fatality = c->combat->fatality;
	if (fatality.has_value() && fatality->turnToTargetSeconds > 0.0f && c->hasTarget) {
		turnTimer_ = fatality->turnToTargetSeconds;
		c->FaceTargetSmoothly(c->GetTargetPositionOrSelf(), 6.0f / turnTimer_);	// 時間内にほぼ正対し終える速さ
	}
}

void EnemyStateBroken::Update(EnemyStateContext* c, float deltaTime)
{
	elapsed_ += deltaTime;

	if (turnTimer_ > 0.0f) {
		turnTimer_ -= deltaTime;
		if (turnTimer_ <= 0.0f) c->StopFacingTarget();	// 以降、崩れ中は向きを変えない
	}

	timer_ -= deltaTime;
	if (timer_ <= 0.0f) c->requester->RecoverFromBroken();
}
