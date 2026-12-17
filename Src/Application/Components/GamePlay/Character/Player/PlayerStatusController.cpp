
// PlayerStatusController.cpp
#include "PlayerStatusController.h"

#include "PlayerAttackSelector.h"
#include "PlayerFacingComponent.h"
#include "PlayerCombatMovementComponent.h"

#include "../Common/HealthComponent.h" 
#include "../Common/PostureComponent.h" 
#include "../Common/HitReactionComponent.h"
#include "../../../Physics/Collision/ColliderComponent.h"
#include "PlayerInkGaugeComponent.h"
#include "PlayerFatalityComponent.h"
#include "../Enemy/EnemyTrace.h"
#include "../Common/ISyncroAnimation.h"
#include "Application/Definitions/Character/Common/FatalityData.h"
#include "../../../Core/TransformComponent.h"
#include <cassert>

namespace
{
	ActionKind ToActionKind(CombatState state)
	{
		switch (state) {
		case CombatState::None: return ActionKind::None;
		case CombatState::AttackWindup:
		case CombatState::AttackActive:
		case CombatState::AttackRecovery: return ActionKind::Attack;
		case CombatState::AttackCharge: return ActionKind::Charge;
		case CombatState::Evade:
		case CombatState::EvadeRecovery: return ActionKind::Evade;
		case CombatState::Guard: return ActionKind::Guard;
		case CombatState::StaggerSmall:
		case CombatState::StaggerLarge: return ActionKind::Reaction;
		case CombatState::Fatality: return ActionKind::Fatality;
		default: return ActionKind::Other;
		}
	}
}

void PlayerStatusController::Awake()
{
	ctx_.owner = GetOwner();
	ctx_.input = GetOwner()->GetComponent<PlayerInputComponent>();
	ctx_.lockOn = GetOwner()->GetComponent<PlayerLockOnComponent>();
	ctx_.movementAnimation = GetOwner()->GetComponent<PlayerMovementAnimationComponent>();
	ctx_.animator = GetOwner()->GetComponent<ModelAnimatorComponent>();
	ctx_.weaponSet = GetOwner()->GetComponent<WeaponSetComponent>();
	ctx_.attackSelector = GetOwner()->GetComponent<PlayerAttackSelector>();
	ctx_.facing = GetOwner()->GetComponent<PlayerFacingComponent>();
	ctx_.combatMovement = GetOwner()->GetComponent<PlayerCombatMovementComponent>();
	ctx_.inkGauge = GetOwner()->GetComponent<PlayerInkGaugeComponent>();
	ctx_.posture = GetOwner()->GetComponent<PostureComponent>();
	fatality_ = GetOwner()->GetComponent<PlayerFatalityComponent>();
	ctx_.requester = this;
	health_ = GetOwner()->GetComponent<HealthComponent>();
	if (!judge_) judge_ = std::make_unique<PlayerJudge>(ctx_.input);

	// Stateが前提とするコンポーネント。欠けていれば構成ミス。
	assert(ctx_.animator && ctx_.combatMovement && ctx_.facing && ctx_.lockOn && ctx_.weaponSet && ctx_.attackSelector);

	// 自分自身をIHitReactionQueryとして登録
	if (HitReactionComponent* hitReaction = GetOwner()->GetComponent<HitReactionComponent>()) {
		hitReaction->SetQuerySource(this);
		if (ctx_.weaponSet != nullptr) {
			if (WeaponComponent* mainWeapon = ctx_.weaponSet->GetWeapon(kMainWeaponSlot)) {
				hitReaction->SetWeapon(Handle<WeaponComponent>(mainWeapon));
			}
		}
	}

	// 初期状態のセット
	TransitionTo(&stateNone_);
}

void PlayerStatusController::Update(float deltaTime)
{
	EnemyTrace::Tick(this);

	// 死亡検知。Stateは一度入ったら抜けない。
	if (!IsDead() && health_ != nullptr && health_->IsDead()) {
		Die();
	}
	if (IsDead()) {
		stateMachine_.Update(&ctx_, deltaTime);
		TraceFrame();
		return; // 入力・移動処理は一切行わない
	}

	if (ctx_.input != nullptr) {
		const PlayerIntent& intent = ctx_.input->GetIntent();
		movementDriver_.Tick(ctx_, intent, *this, deltaTime);
		HandleLockToggle();
		judge_->Tick(*this, *this, deltaTime);
	}

	// ロック中の向き固定・移動状態の更新は、いずれもCombatState::Noneの間だけ行う
	if (GetCombatState() == CombatState::None) {
		if (ctx_.facing != nullptr) {
			ctx_.facing->UpdateLockOnFacing(ctx_.movementState == MovementState::Run);
		}
		if (ctx_.combatMovement != nullptr) {
			ctx_.combatMovement->UpdateMovementState(ctx_.movementState, deltaTime);
		}
	}

	// 戦闘状態の更新は共通StateMachineに丸投げ
	stateMachine_.Update(&ctx_, deltaTime);
	TraceFrame();
}

bool PlayerStatusController::Allows(PlayerAction action) const
{
	if (!IsActionPermitted(action)) return false;
	return stateMachine_.Current()->Allows(action, &ctx_);
}

bool PlayerStatusController::TryStartAttack()
{
	if (!CanStartAttack()) return false;
	if (ctx_.attackSelector == nullptr || !ctx_.attackSelector->TryResolveNext(ActionCommand::Attack)) return false;

	ForceTransitionTo(&stateAttack_);
	return true;
}

bool PlayerStatusController::RequestAttack(const PlayerAttackRequest& request)
{
	if (ctx_.attackSelector == nullptr || !ctx_.attackSelector->TryResolveById(request.attackId)) return false;

	ForceTransitionTo(&stateAttack_);
	return true;
}

bool PlayerStatusController::TryStartEvade(const Math::Vector3& direction)
{
	if (!CanStartEvade()) return false;
	stateEvade_.Setup(direction);
	TransitionTo(&stateEvade_);
	return true;
}

bool PlayerStatusController::TryStartGuard()
{
	if (!CanStartGuard()) return false;
	stateGuard_.SetUp(&ctx_);
	ForceTransitionTo(&stateGuard_);
	return true;
}

bool PlayerStatusController::TryStartCharge()
{
	if (!CanStartAttack() || !CanStartGuard()) return false;

	// チャージ技はコマンドChargeAttackで解決する。溜めはStateAttackのAttackChargeが担当。
	if (ctx_.attackSelector == nullptr || !ctx_.attackSelector->TryResolveNext(ActionCommand::ChargeAttack)) return false;

	ForceTransitionTo(&stateAttack_);
	return true;
}

bool PlayerStatusController::TryStartFatality()
{
	if (!CanStartAttack() || fatality_ == nullptr) return false;

	GameObject* target = FindFatalityTarget().Resolve();
	if (target == nullptr || !fatality_->CanBegin(target)) return false;

	stateFatality_.Setup(fatality_);
	ForceTransitionTo(&stateFatality_); // 前のStateのExitを先に済ませる
	fatality_->Begin(target);
	return true;
}

Handle<GameObject> PlayerStatusController::FindFatalityTarget() const
{
	const SceneContext* scene = GetOwner()->GetContext();
	TransformComponent* selfTransform = GetOwner()->GetComponent<TransformComponent>();
	if (scene == nullptr || selfTransform == nullptr) return Handle<GameObject>();
	const Math::Vector3 playerPos = selfTransform->GetPosition();

	// 崩れ中かつ範囲内の対象か
	auto isFatalizable = [&](GameObject* obj) -> bool {
		if (obj == nullptr || obj == GetOwner()) return false;
		TransformComponent* tf = obj->GetComponent<TransformComponent>();
		if (tf == nullptr) return false;
		for (ISyncroAnimation* target : obj->GetTagged<ISyncroAnimation>()) {
			const FatalityData* data = target->GetFatalityData();
			if (!target->CanBeFatalized() || data == nullptr) continue;
			if (data->IsInRange(tf->GetPosition(), tf->GetRotation(), playerPos)) return true;
		}
		return false;
	};

	// ロック中の対象を優先する
	GameObject* locked = scene->lockedTarget.Resolve();
	if (isFatalizable(locked)) return Handle<GameObject>(locked);

	// いなければ範囲内で最も近い対象
	GameObject* nearest = nullptr;
	float nearestDistSq = FLT_MAX;
	if (scene->objectManager != nullptr) {
		scene->objectManager->ForEachObject([&](GameObject* obj) {
			if (!isFatalizable(obj)) return;
			TransformComponent* tf = obj->GetComponent<TransformComponent>();
			const float distSq = (tf->GetPosition() - playerPos).LengthSquared();
			if (distSq < nearestDistSq) { nearestDistSq = distSq; nearest = obj; }
		});
	}
	return Handle<GameObject>(nearest);
}

void PlayerStatusController::ApplyStagger(bool isLarge)
{
	if (IsDead()) return; // 死亡後のよろけで上書きされない
	if (GetCombatState() == CombatState::Fatality) return; // 致命中はよろけない
	stateStagger_.Setup(isLarge); // 継続時間はStateStagger側のdata_から決める
	ForceTransitionTo(&stateStagger_);
}

void PlayerStatusController::Die()
{
	if (IsDead()) return;
	ForceTransitionTo(&stateDead_);
}

void PlayerStatusController::NotifyParrySuccess()
{
	// パリィはGuard中にしか成立し得ないため、Guard中でなければ何もしない
	if (GetCombatState() == CombatState::Guard) {
		stateGuard_.ParrySuccess(&ctx_);
	}
}

void PlayerStatusController::NotifyGuardHit()
{
	if (GetCombatState() == CombatState::Guard) {
		stateGuard_.GuardHit(&ctx_);
	}
}

void PlayerStatusController::RequestGuardRelease()
{
	if (GetCombatState() == CombatState::Guard) {
		stateGuard_.RequestRelease(&ctx_);
	}
}

void PlayerStatusController::TryLockOn()
{
	if (ctx_.lockOn != nullptr) ctx_.lockOn->TryLockOn();
}

void PlayerStatusController::ClearLockOn()
{
	if (ctx_.lockOn != nullptr) ctx_.lockOn->ClearLockOn();
}

bool PlayerStatusController::IsLockedOn() const
{
	return ctx_.IsLockedOn();
}

void PlayerStatusController::SetWeapon(Handle<WeaponComponent> weapon)
{
	if (WeaponSetComponent* weaponSet = GetOwner()->GetComponent<WeaponSetComponent>()) {
		weaponSet->RegisterWeapon(kMainWeaponSlot, weapon);
	}
}

void PlayerStatusController::TransitionTo(IPlayerState* nextState)
{
	// 通常の(失敗しうる)遷移。prevStateをOnStateChanged側で参照できるよう、
	// 遷移前にCurrent()を取得してから渡す。
	IPlayerState* prevState = stateMachine_.Current();
	if (stateMachine_.TransitionTo(&ctx_, nextState)) {
		OnStateChanged(prevState, nextState);
	}
}

void PlayerStatusController::ForceTransitionTo(IPlayerState* nextState)
{
	// 強制(必ず成功する)遷移。TryStartAttack/ApplyStaggerのように
	// CanStartXxx()を独自に判定済みで、StateMachine側の可否判定を
	// バイパスしたい場合に使う。
	IPlayerState* prevState = stateMachine_.Current();
	stateMachine_.ForceTransitionTo(&ctx_, nextState);
	OnStateChanged(prevState, nextState);
}

void PlayerStatusController::OnStateChanged(IPlayerState* prevState, IPlayerState* nextState)
{
	// 発行済みチケットのStateを離れたら結果を確定する。
	if (ticket_.IsRunning() && nextState != ticketState_) {
		ticket_.Finish(leaveResult_);
	}

	if (ctx_.combatMovement != nullptr) {
		ctx_.combatMovement->SetMovementEnabled(nextState == &stateNone_);
	}
	if (ctx_.facing != nullptr) {
		// None: movement追従で向く。Attack: FaceAttackTarget()のoverrideで向く。
		// Evade/Guard/Stagger/Deadはfacing完全停止(現在の向きを保つ)。
		ctx_.facing->SetFacingEnabled(nextState == &stateNone_ || nextState == &stateAttack_);

		if (nextState != &stateAttack_) {
			ctx_.facing->ClearAttackFacingOverride();
		}
	}

	if (ctx_.attackSelector == nullptr) return;

	if (nextState == &stateAttack_) {
		// 新しい攻撃を実際に開始した時点で通知する
		// (次にどの技かの選択自体はTryStartAttack内で既に解決済み)。
		ctx_.attackSelector->NotifyAttackStarted();
		return;
	}

	if (prevState == &stateAttack_ && nextState == &stateNone_) {
		// AttackのRecoveryが(中断されずに)自然終了してNoneへ戻った場合のみ、
		// コンボ継続受付ウィンドウを開く。何秒開けるかはAttackData側の
		// 値(cancelData.comboWindowAfterRecovery)を使う。
		ctx_.attackSelector->NotifyRecoveryFinishedNaturally(
			ctx_.attackSelector->GetCurrentAttackData().cancelData.comboWindowAfterRecovery);
		return;
	}

	// Evade/Guard/Staggerへの割り込みなど、それ以外の遷移では
	// コンボ継続を認めず即座に打ち切る。
	ctx_.attackSelector->ResetCombo();
}


// --- 状態遷移(チケット結果の区別) ------------------------------------------
void PlayerStatusController::ChangeStateToNone()
{
	leaveResult_ = ActionResult::Completed;
	TransitionTo(&stateNone_);
	leaveResult_ = ActionResult::Interrupted;
}

void PlayerStatusController::CancelToNone()
{
	leaveResult_ = ActionResult::Interrupted;
	TransitionTo(&stateNone_);
}

void PlayerStatusController::HandleLockToggle()
{
	// ロック切替は戦闘状態に依らず常に処理する。
	if (ctx_.input == nullptr) return;
	if (!ctx_.input->GetBuffer().Consume(PlayerInputCommand::LockToggle)) return;

	if (IsLockedOn()) ClearLockOn();
	else TryLockOn();
}

ActionTicket PlayerStatusController::BeginTicket(IPlayerState* state)
{
	ticket_.Begin(nextTicketId_);
	ticketState_ = state;
	return ActionTicket{ nextTicketId_++ };
}

// --- IActionHost ----------------------------------------------------------
ActionTicket PlayerStatusController::Request(const AttackRequest& request)
{
	const bool charge = request.variant == AttackVariant::Charge;
	if (!IsActionPermitted(charge ? PlayerAction::Charge : PlayerAction::Attack)) return ActionTicket();

	bool started = false;
	if (!request.attackId.empty()) {
		started = CanStartAttack() && RequestAttack(PlayerAttackRequest{ request.attackId });
	} else {
		started = charge ? TryStartCharge() : TryStartAttack();
	}
	return started ? BeginTicket(&stateAttack_) : ActionTicket();
}

ActionTicket PlayerStatusController::Request(const EvadeRequest& request)
{
	if (!IsActionPermitted(PlayerAction::Evade) || !TryStartEvade(request.direction)) return ActionTicket();
	return BeginTicket(&stateEvade_);
}

ActionTicket PlayerStatusController::Request(const GuardRequest&)
{
	if (!IsActionPermitted(PlayerAction::Guard) || !TryStartGuard()) return ActionTicket();
	return BeginTicket(&stateGuard_);
}

ActionTicket PlayerStatusController::Request(const FatalityRequest&)
{
	if (!IsActionPermitted(PlayerAction::Fatality) || !TryStartFatality()) return ActionTicket();
	return BeginTicket(&stateFatality_);
}

bool PlayerStatusController::CanRequest(const AttackRequest& request) const
{
	const bool charge = request.variant == AttackVariant::Charge;
	if (!IsActionPermitted(charge ? PlayerAction::Charge : PlayerAction::Attack)) return false;
	return CanStartAttack() && (!charge || CanStartGuard());
}

void PlayerStatusController::Cancel(ActionTicket ticket)
{
	if (!ticket.IsValid() || ticket.id != ticket_.id || !ticket_.IsRunning()) return;
	if (stateMachine_.Current() == ticketState_) CancelToNone();
}

void PlayerStatusController::Release(ActionKind kind)
{
	if (kind != ActionKind::Guard) return;
	if (GetCombatState() == CombatState::Guard && CanReleaseGuard()) RequestGuardRelease();
}

// 現行のチケットでなければInterrupted(古いチケットの結果は保持しない)。
ActionResult PlayerStatusController::Query(ActionTicket ticket) const
{
	if (!ticket.IsValid()) return ActionResult::Rejected;
	if (ticket.id == ticket_.id) return ticket_.result;
	return ActionResult::Interrupted;
}

ActionPhaseInfo PlayerStatusController::CurrentPhase() const
{
	const CombatState state = GetCombatState();
	return { ToActionKind(state), static_cast<int>(state), GetCombatElapsed() };
}

void PlayerStatusController::SetMoveIntent(const MoveIntent&)
{
	// プレイヤーの移動はPlayerMovementDriverがPlayerIntentから処理する(意図的に空)。
}

// --- IJudgeSensors --------------------------------------------------------
Math::Vector3 PlayerStatusController::SelfPosition() const
{
	TransformComponent* tf = GetOwner()->GetComponent<TransformComponent>();
	return tf != nullptr ? tf->GetPosition() : Math::Vector3::Zero;
}

bool PlayerStatusController::TryGetTargetPosition(Math::Vector3& out) const
{
	const SceneContext* scene = GetOwner()->GetContext();
	if (scene == nullptr) return false;

	GameObject* locked = scene->lockedTarget.Resolve();
	if (locked == nullptr) return false;

	TransformComponent* tf = locked->GetComponent<TransformComponent>();
	if (tf == nullptr) return false;

	out = tf->GetPosition();
	return true;
}

bool PlayerStatusController::IsActionPermitted(ActionKind kind) const
{
	switch (kind) {
	case ActionKind::Attack:   return IsActionPermitted(PlayerAction::Attack);
	case ActionKind::Charge:   return IsActionPermitted(PlayerAction::Charge);
	case ActionKind::Evade:    return IsActionPermitted(PlayerAction::Evade);
	case ActionKind::Guard:    return IsActionPermitted(PlayerAction::Guard);
	case ActionKind::Fatality: return IsActionPermitted(PlayerAction::Fatality);
	default: return true;
	}
}

// --- 前後比較用ログ ---------------------------------------------------------
void PlayerStatusController::TraceFrame()
{
	if (!EnemyTrace::IsEnabled()) return;

	// 戦闘状態とロック状態は変化した時だけ、位置は毎フレーム書く。
	const int combat = static_cast<int>(GetCombatState());
	if (combat != traceCombat_) {
		traceCombat_ = combat;
		EnemyTrace::Write(this, "COMBAT %d", combat);
	}

	const int lock = IsLockedOn() ? 1 : 0;
	if (lock != traceLock_) {
		traceLock_ = lock;
		EnemyTrace::Write(this, "LOCK %d", lock);
	}

	if (TransformComponent* tf = GetOwner()->GetComponent<TransformComponent>()) {
		const Math::Vector3 p = tf->GetPosition();
		EnemyTrace::Write(this, "POS %.3f %.3f %.3f", p.x, p.y, p.z);
	}
}
