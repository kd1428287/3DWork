#include "EnemyStatusController.h"
#include <cassert>
#include <cmath>
#include "../Common/CharacterEvents.h"
#include "Application/Core/EventBus/Events/AudioEvents.h"

namespace
{
	// 技の要求はidで行うため、空idがあると攻撃できない。
	[[maybe_unused]] bool HasEmptyAttackId(const EnemyAIData& data)
	{
		for (const auto* pool : { &data.attacks, &data.gapCloserAttacks }) {
			for (const auto& atk : *pool) {
				if (atk.id.empty()) return true;
			}
		}
		return false;
	}
}

// --- 生成・ライフサイクル -------------------------------------------------
EnemyStatusController::EnemyStatusController(GameObject* owner)
	: ComponentBase(owner),
	judge_(judgeData_, [this](EnemyJudge* judge) { return behavior_->BuildTree(judge); })
{
	stateAttack_.SetComboPolicy(&judge_);

	const uint32_t index = s_spawnCounter_++;
	rng_.seed(s_debugSeed_.has_value() ? (*s_debugSeed_ + index) : std::random_device{}());
}

void EnemyStatusController::SetConfig(const Config& config)
{
	assert(config.data.ValidateAttacks() && "EnemyAIData: attack idの重複、またはcomboLinksの参照先不在");
	assert(!HasEmptyAttackId(config.data) && "EnemyAIData: attack idが空(技の要求はidで行う)");

	// 読み込み用の平坦なデータを、判断用/実行用/移動アニメに分けて持つ
	const EnemyDefinition def = SplitEnemyAIData(config.data);
	judgeData_ = def.judge;
	combat_ = def.combat;
	movement_ = def.movement;
}

void EnemyStatusController::SetBehavior(std::unique_ptr<IEnemyBehavior> behavior)
{
	behavior_ = std::move(behavior);
}

void EnemyStatusController::OnDestroy()
{
	telegraph_.Destroy();
}

void EnemyStatusController::SetDebugSeed(uint32_t seed)
{
	s_debugSeed_ = seed;
	s_spawnCounter_ = 0;
}

void EnemyStatusController::Awake()
{
	assert(behavior_ != nullptr && "EnemyStatusController: SetBehavior()をAwake前に呼ぶこと");
	GameObject* owner = GetOwner();
	transform_ = owner->GetComponent<TransformComponent>();
	movementComponent_ = owner->GetComponent<MovementComponent>();
	modelAnimatorComponent_ = owner->GetComponent<ModelAnimatorComponent>();
	postureComponent_ = owner->GetComponent<PostureComponent>();
	healthComponent_ = owner->GetComponent<HealthComponent>();
	lifeComponent_ = owner->GetComponent<LifeComponent>();	// 任意
	// Life消費をDownではなく致命完了(FatalityFinished)まで遅らせる
	if (lifeComponent_ != nullptr) lifeComponent_->SetDeferToFatality(true);
	weaponSet_ = owner->GetComponent<WeaponSetComponent>();
	facingDirectionComponent_ = owner->GetComponent<FacingDirectionComponent>();	// 任意
	dissolve_ = owner->GetComponent<DissolveComponent>();	// 任意(消滅演出)
	telegraph_.Init(owner, transform_, weaponSet_, this);

	// ステートの共有コンテキスト。ここで束ねたものだけがステートから見える。
	ctx_.owner = owner;
	ctx_.transform = transform_;
	ctx_.movement = movementComponent_;
	ctx_.animator = modelAnimatorComponent_;
	ctx_.facing = facingDirectionComponent_;
	ctx_.weaponSet = weaponSet_;
	ctx_.posture = postureComponent_;
	ctx_.health = healthComponent_;
	ctx_.life = lifeComponent_;
	ctx_.telegraph = &telegraph_;
	ctx_.reactionQueue = &reactionQueue_;
	ctx_.requester = this;
	ctx_.combat = &combat_;
	ctx_.sound = &sound_;
	ctx_.traceKey = this;

	stateMachine_.ForceTransitionTo(&ctx_, &stateNone_);

	// Awake前にSetWeapon()で溜めた武器をここで登録する
	if (weaponSet_ != nullptr) {
		for (auto& [slot, weapon] : pendingWeapons_) {
			weaponSet_->RegisterWeapon(slot, weapon);
		}
		pendingWeapons_.clear();
	}

	if (movementComponent_ != nullptr) {
		movementComponent_->SetMovementSource(this);
	}

	// 被弾処理の問い合わせ先に自分を登録し、鍔迫り合い演出用にメイン武器も渡す
	if (HitReactionComponent* hitReaction = owner->GetComponent<HitReactionComponent>()) {
		hitReaction->SetQuerySource(this);
		if (weaponSet_ != nullptr) {
			if (WeaponComponent* mainWeapon = weaponSet_->GetWeapon(kMainWeaponSlot)) {
				hitReaction->SetWeapon(Handle<WeaponComponent>(mainWeapon));
			}
		}
	}

	EventBus& localBus = owner->GetLocalEventBus();

	if (healthComponent_ != nullptr) {
		diedSubscriber_ = localBus.SubscribeScoped<Events::Died>(
			[this](const Events::Died&) { OnDied(); });
	}

	parrySucceededSubscriber_ = localBus.SubscribeScoped<Events::AttackDeflected>(
		[this](const Events::AttackDeflected& e) { OnAttackDeflected(e); });

	// 溜め中に中断できる攻撃を受けた時の中断用(ダメージ処理はHitReactionComponentが行う)
	attackHitSubscriber_ = localBus.SubscribeScoped<Events::AttackHit>(
		[this](const Events::AttackHit& e) { OnAttackHit(e); });

	// HP0(Down)で崩れへ入る。Life消費は致命完了(FatalityFinished)まで遅れる
	downSubscriber_ = localBus.SubscribeScoped<Events::Down>(
		[this](const Events::Down&) { EnterBroken(true); });
	resurrectSubscriber_ = localBus.SubscribeScoped<Events::Resurrect>(
		[this](const Events::Resurrect&) { OnResurrected(); });

	attackPermissionSubscriber_ = localBus.SubscribeScoped<Events::AttackPermissionChanged>(
		[this](const Events::AttackPermissionChanged& e) { attackAllowed_ = e.allowed; });

	// 演出を挟まず即死させる(残機も無視)
	enemyKillSubscriber_ = GLOBALEVENT->SubscribeScoped<Events::EnemyKill>(
		[this](const Events::EnemyKill&) {
			if (lifeComponent_ != nullptr) lifeComponent_->ForceKill();
			else if (healthComponent_ != nullptr) healthComponent_->SetCurrent(0);
		});

	judge_.BuildTree();
	behavior_->OnSpawned(this);
}

void EnemyStatusController::Update(float deltaTime)
{
	EnemyTrace::Tick(this);
	if (EnemyTrace::IsEnabled() && transform_ != nullptr) {
		const Math::Vector3 p = transform_->GetPosition();
		const Math::Quaternion q = transform_->GetRotation();
		EnemyTrace::Write(this, "POS %.3f %.3f %.3f ROT %.3f %.3f %.3f %.3f", p.x, p.y, p.z, q.x, q.y, q.z, q.w);
	}

	frameDeltaTime_ = deltaTime;
	ctx_.targetTransform = FindPlayerTransform();
	SyncTarget();

	// 更新前の状態で分岐する。ステート内で遷移しても、その遷移は次フレームから効く。
	const CombatState state = GetCombatState();
	stateMachine_.Update(&ctx_, deltaTime);

	if (state == CombatState::Dead) return;

	// 崩れ/致命中は判断層を止める(演出は各Behaviorのフックが再生する)
	if (IsDownState(state)) {
		ApplyRootMotion();	// 致命アニメがルートモーションを使う場合のため
		return;
	}

	// 実行部品を先に進め、完了を同フレームの判断層が観測できるようにする
	judge_.Tick(*this, *this, deltaTime);

	telegraph_.Update();
	ApplyRootMotion();
}

// --- IMovementSource ------------------------------------------------------
Math::Vector3 EnemyStatusController::GetDesiredVelocity()
{
	return ctx_.desiredVelocity;
}

// --- 戦闘状態 -------------------------------------------------------------
CombatState EnemyStatusController::GetCombatState() const
{
	const IEnemyState* state = stateMachine_.Current();
	return state != nullptr ? state->GetDetailedState() : CombatState::None;
}

// --- IActionHost ----------------------------------------------------------
ActionTicket EnemyStatusController::Request(const AttackRequest& request)
{
	if (!CanRequest(request)) {
		EnemyTrace::Write(this, "REQ attack id=%s rejected", request.attackId.c_str());
		return ActionTicket();
	}

	const uint32_t id = nextTicketId_++;
	EnemyTrace::Write(this, "REQ attack id=%s ticket=%u", request.attackId.c_str(), id);
	SyncTarget();	// 開始Tickの正対は、今フレームの索敵結果を使う
	stateAttack_.Setup(*combat_.FindAttack(request.attackId));
	ForceTransitionTo(&stateAttack_);
	stateAttack_.BeginTicket(id);
	stateAttack_.Update(&ctx_, frameDeltaTime_);	// 開始Tickで1フレーム進める
	return ActionTicket{ id };
}

ActionTicket EnemyStatusController::Request(const ReactionRequest& request)
{
	if (IsDown()) return ActionTicket();

	const uint32_t id = nextTicketId_++;
	const auto clip = combat_.oneShotAnimations.find(request.key);
	if (clip == combat_.oneShotAnimations.end()) {
		EnemyTrace::Write(this, "REQ reaction key=%s rejected", request.key.c_str());
		return ActionTicket();
	}

	// 反応は攻撃を中断する(攻撃のExit()が後始末をする)。再生中の反応のやり直しは結果ログを出さない。
	stateReaction_.Setup(request.key, clip->second);
	traceLeave_ = stateMachine_.Current() != &stateReaction_;
	ForceTransitionTo(&stateReaction_);
	traceLeave_ = true;
	stateReaction_.BeginTicket(id);
	stateReaction_.Step(&ctx_, frameDeltaTime_);	// 開始Tickで1フレーム進める
	EnemyTrace::Write(this, "REQ reaction key=%s ticket=%u", request.key.c_str(), id);
	return ActionTicket{ id };
}

bool EnemyStatusController::CanRequest(const AttackRequest& request) const
{
	// Noneのときだけ受け付ける(崩れ/致命/死亡は別ステートなので自然に弾かれる)
	return stateMachine_.Current() == &stateNone_ && combat_.FindAttack(request.attackId) != nullptr;
}

void EnemyStatusController::Cancel(ActionTicket ticket)
{
	if (!ticket.IsValid()) return;
	if (ticket.id == stateAttack_.Slot().id) {
		if (stateMachine_.Current() == &stateAttack_) CancelToNone();
	}
	else if (ticket.id == stateReaction_.Slot().id) {
		if (stateMachine_.Current() == &stateReaction_) CancelToNone();
	}
}

// 現行のチケットでなければInterrupted(古いチケットの結果は保持しない)。
ActionResult EnemyStatusController::Query(ActionTicket ticket) const
{
	if (!ticket.IsValid()) return ActionResult::Rejected;
	if (ticket.id == stateAttack_.Slot().id) return stateAttack_.Slot().result;
	if (ticket.id == stateReaction_.Slot().id) return stateReaction_.Slot().result;
	return ActionResult::Interrupted;
}

ActionPhaseInfo EnemyStatusController::CurrentPhase() const
{
	const IEnemyState* state = stateMachine_.Current();
	if (state == nullptr) return ActionPhaseInfo();
	return { state->Kind(), state->PhaseIndex(), state->GetElapsed() };
}

void EnemyStatusController::SetMoveIntent(const MoveIntent& intent)
{
	if (intent.gait == Gait::Idle) {
		StopMovement();
		PlayAnimation(movement_.idle);
		return;
	}

	SetMovementSpeed(intent.speed);
	SetDesiredVelocity(intent.direction);
	PlayAnimation(intent.gait == Gait::Run ? movement_.run : movement_.walk);
}

// --- IJudgeSensors --------------------------------------------------------
Math::Vector3 EnemyStatusController::SelfPosition() const
{
	return GetPosition();
}

bool EnemyStatusController::TryGetTargetPosition(Math::Vector3& out) const
{
	if (ctx_.targetTransform == nullptr || transform_ == nullptr) return false;
	out = ctx_.targetTransform->GetPosition();
	return true;
}

bool EnemyStatusController::IsActionPermitted(ActionKind kind) const
{
	return kind != ActionKind::Attack || attackAllowed_;
}

const ReactionRequest* EnemyStatusController::PendingReaction() const
{
	return reactionQueue_.Pending();
}

float EnemyStatusController::Random01() const
{
	// 上位24bitで0以上1未満にする
	const float value = static_cast<float>(rng_() >> 8) * (1.0f / 16777216.0f);
	EnemyTrace::Write(this, "RAND %.6f", value);
	return value;
}

// --- IHitReactionQuery ----------------------------------------------------
bool EnemyStatusController::IsGuarding() const
{
	// 敵は能動ガードをしない。アーマーはIsHyperArmor()で扱う
	return false;
}

bool EnemyStatusController::IsHyperArmor() const
{
	// ハイパーアーマー無しの敵は、攻撃中も常に被弾で怯む
	return combat_.hyperArmor && !ctx_.isVulnerable;
}

bool EnemyStatusController::IsInParryWindow() const
{
	return false;
}

void EnemyStatusController::NotifyParrySuccess()
{
}

void EnemyStatusController::NotifyGuardHit()
{
}

void EnemyStatusController::EnterStagger(bool isLarge)
{
	if (IsDown()) return;

	// 体幹崩壊は通常の怯みではなく崩れ(致命待ち)として扱う
	if (isLarge) {
		EnterBroken(false);
		return;
	}

	// スタン時間はBehavior側で決めるためdurationは0を渡す
	if (behavior_) behavior_->OnStaggered(this, false, 0.0f);
}

// --- ISyncroAnimation -----------------------------------------------------
void EnemyStatusController::NotifyLethalAnimation()
{
	if (!CanBeFatalized()) return;

	// 中断されたら崩れの残り時間で戻れるよう、今の残りを渡しておく
	stateFatalized_.Setup(stateBroken_.Remaining());
	TransitionTo(&stateFatalized_);	// OnStateChangedでBehavior::OnFatalizedを呼ぶ
}

bool EnemyStatusController::CanBeFatalized() const
{
	// 正対中は向きが変わるため、固定されるまで受け付けない
	return stateMachine_.Current() == &stateBroken_ && combat_.fatality.has_value() && stateBroken_.IsTurnFinished();
}

const FatalityData* EnemyStatusController::GetFatalityData() const
{
	return combat_.fatality.has_value() ? &*combat_.fatality : nullptr;
}

// 被致命クリップの長さ。2者の同期はこれを基準にする。
float EnemyStatusController::GetFatalityDuration() const
{
	const auto it = combat_.oneShotAnimations.find(combat_.reactionTable.fatalized);
	return (it != combat_.oneShotAnimations.end()) ? it->second.duration : 0.0f;
}

// 致命が中断された。崩れへ戻り、崩れの残り時間が尽きるまで再び致命できる。
void EnemyStatusController::NotifyFatalityInterrupted()
{
	if (stateMachine_.Current() != &stateFatalized_) return;

	stateBroken_.SetupResume(stateFatalized_.BrokenRemaining());
	TransitionTo(&stateBroken_);
}

// --- データ/Blackboard ----------------------------------------------------
const EnemyCombatBehaviorDefinition& EnemyStatusController::GetCombat() const
{
	return combat_;
}

Blackboard& EnemyStatusController::GetBlackboard()
{
	return judge_.GetBlackboard();
}

const Blackboard& EnemyStatusController::GetBlackboard() const
{
	return judge_.GetBlackboard();
}

Math::Vector3 EnemyStatusController::GetPosition() const
{
	return transform_ != nullptr ? transform_->GetPosition() : Math::Vector3::Zero;
}

// --- 索敵 -----------------------------------------------------------------
bool EnemyStatusController::HasTarget() const
{
	return judge_.HasTarget();
}

float EnemyStatusController::DistanceToTarget() const
{
	return judge_.DistanceToTarget();
}

bool EnemyStatusController::IsTargetInAttackRange() const
{
	return judge_.IsTargetInAttackRange();
}

bool EnemyStatusController::IsTargetInGapCloserRange() const
{
	return judge_.IsTargetInGapCloserRange();
}

bool EnemyStatusController::IsAttackOnCooldown() const
{
	return judge_.IsAttackOnCooldown();
}

Math::Vector3 EnemyStatusController::GetTargetPositionOrSelf() const
{
	if (HasTarget() && ctx_.targetTransform != nullptr) return ctx_.targetTransform->GetPosition();
	return GetPosition();
}

TransformComponent* EnemyStatusController::FindPlayerTransform() const
{
	const SceneContext* context = GetOwner()->GetContext();
	if (context == nullptr) return nullptr;

	// SceneContext::player(PlayerComponentが自己登録する弱参照)経由で取得する
	GameObject* player = context->player.Resolve();
	return (player != nullptr) ? player->GetComponent<TransformComponent>() : nullptr;
}

void EnemyStatusController::SyncTarget()
{
	ctx_.hasTarget = judge_.HasTarget();
}

// --- 反応 -----------------------------------------------------------------
void EnemyStatusController::RequestReaction(const std::string& oneShotAnimationKey, ReactionPriority priority)
{
	// 演出が定義されていない敵種は要求自体を捨てる
	if (combat_.oneShotAnimations.count(oneShotAnimationKey) == 0) return;

	// 攻撃のWindup/Active中は通常被弾で怯まない(大スタン・パリィされは通す)
	if (priority == ReactionPriority::HitReaction && ctx_.isAttackCommitted) return;

	reactionQueue_.Push(oneShotAnimationKey, priority);
}

void EnemyStatusController::ClearPendingReaction()
{
	reactionQueue_.Clear();
}

// --- 遷移 -----------------------------------------------------------------
void EnemyStatusController::TransitionTo(IEnemyState* next)
{
	IEnemyState* prev = stateMachine_.Current();
	if (stateMachine_.TransitionTo(&ctx_, next)) OnStateChanged(prev, next);
}

void EnemyStatusController::ForceTransitionTo(IEnemyState* next)
{
	IEnemyState* prev = stateMachine_.Current();
	stateMachine_.ForceTransitionTo(&ctx_, next);
	OnStateChanged(prev, next);
}

// 遷移後の副作用。ステートはBehaviorや判断層を知らないため、ここで橋渡しする。
void EnemyStatusController::OnStateChanged(IEnemyState* prev, IEnemyState* next)
{
	const CombatState before = prev != nullptr ? prev->GetDetailedState() : CombatState::None;
	const CombatState after = next != nullptr ? next->GetDetailedState() : CombatState::None;

	const bool wasDown = before == CombatState::Broken || before == CombatState::Fatalized;
	const bool isDown = after == CombatState::Broken || after == CombatState::Fatalized;
	judge_.GetBlackboard().SetBool(EnemyBlackboardKeys::IsBroken, isDown);

	// 崩れ/致命から戻る時は、中断したBTノードの状態を引きずらないよう作り直す
	if (wasDown && !isDown && after != CombatState::Dead) judge_.BuildTree();

	if (!behavior_) return;
	switch (after) {
	case CombatState::Broken: behavior_->OnBroken(this, stateBroken_.ByHealth()); break;
	case CombatState::Fatalized: behavior_->OnFatalized(this); break;
	case CombatState::Dead: behavior_->OnDied(this); break;
	default: break;
	}
}

void EnemyStatusController::ChangeStateToNone()
{
	leaveResult_ = ActionResult::Completed;
	TransitionTo(&stateNone_);
	leaveResult_ = ActionResult::Interrupted;
}

void EnemyStatusController::CancelToNone()
{
	leaveResult_ = ActionResult::Interrupted;
	TransitionTo(&stateNone_);
}

// --- 移動 -----------------------------------------------------------------
void EnemyStatusController::SetDesiredVelocity(const Math::Vector3& velocity)
{
	ctx_.SetDesiredVelocity(velocity);
}

void EnemyStatusController::StopMovement()
{
	ctx_.StopMovement();
}

void EnemyStatusController::SetMovementSpeed(float speed)
{
	ctx_.SetMovementSpeed(speed);
}

void EnemyStatusController::ApplyRootMotion()
{
	if (modelAnimatorComponent_ == nullptr || transform_ == nullptr) return;

	const Math::Vector3 localDelta = modelAnimatorComponent_->ConsumeRootMotionDelta();
	if (localDelta.LengthSquared() <= 0.0f) return;

	transform_->Translate(Math::Vector3::Transform(localDelta, transform_->GetRotation()));
}

// --- 向き -----------------------------------------------------------------
void EnemyStatusController::FaceHorizontalTarget(const Math::Vector3& targetPosition)
{
	ctx_.FaceHorizontalTarget(targetPosition);
}

void EnemyStatusController::FaceTargetSmoothly(const Math::Vector3& targetPosition, float turnSpeed)
{
	ctx_.FaceTargetSmoothly(targetPosition, turnSpeed);
}

void EnemyStatusController::StopFacingTarget()
{
	ctx_.StopFacingTarget();
}

// --- アニメーション -------------------------------------------------------
void EnemyStatusController::PlayAnimation(const MotionClipData& clip)
{
	ctx_.PlayAnimation(clip);
}

// --- 武器 -----------------------------------------------------------------
void EnemyStatusController::SetWeapon(const std::string& slot, Handle<WeaponComponent> weapon)
{
	if (weaponSet_ != nullptr) {
		weaponSet_->RegisterWeapon(slot, weapon);
	}
	else {
		// Prefab生成時はAwake前に呼ばれるため、一時バッファへ溜める
		pendingWeapons_.emplace_back(slot, weapon);
	}
}

// --- 効果音 ---------------------------------------------------------------
const EnemySoundData& EnemyStatusController::GetSoundData() const
{
	return sound_;
}

void EnemyStatusController::SetSoundData(const EnemySoundData& sound)
{
	sound_ = sound;
}

void EnemyStatusController::PlaySE(const std::string& id) const
{
	ctx_.PlaySE(id);
}

// --- 体幹 -----------------------------------------------------------------
PostureComponent* EnemyStatusController::GetPostureComponent() const
{
	return postureComponent_;
}

// --- 被弾通知 -------------------------------------------------------------
void EnemyStatusController::OnAttackDeflected(const Events::AttackDeflected& e)
{
	if (IsDown()) return;

	// 体幹の加算(NotifyAttacker)と崩しの判定(HitReactionComponent::OnDeflected)は向こうが行う
	if (behavior_) behavior_->OnAttackDeflected(this, e);
}

void EnemyStatusController::OnAttackHit(const Events::AttackHit& e)
{
	if (IsDown() || !ctx_.isInterruptible || !e.damageData.canInterrupt) return;

	ctx_.isInterruptible = false;	// 1回の溜めにつき1度だけ中断する
	if (behavior_) behavior_->OnAttackInterrupted(this);
}

// --- 崩れ(Broken) / 致命(Fatalized) / 死亡(Dead) -------------------------
void EnemyStatusController::EnterBroken(bool byHealth)
{
	// 既に崩れ/致命/死亡なら何もしない(HP0が重なってもLife消費は致命完了で1回だけ)
	if (IsDown()) return;

	SyncTarget();	// 正対の目標に、今の索敵結果を使う
	stateBroken_.Setup(byHealth);
	TransitionTo(&stateBroken_);	// OnStateChangedでBehavior::OnBrokenを呼ぶ
}

void EnemyStatusController::RecoverFromBroken()
{
	// HP0のまま崩れていた場合は少し戻す(SetCurrentはdied_を解除し、復活側でDownは再発行しない)
	if (healthComponent_ != nullptr && healthComponent_->IsDead()) {
		healthComponent_->SetCurrent(healthComponent_->GetMax() * combat_.brokenTimeoutHealRatio);
	}
	RecoverToNormal();
}

void EnemyStatusController::RecoverToNormal()
{
	EnemyTrace::Write(this, "NORMAL");

	if (postureComponent_ != nullptr) {
		postureComponent_->Reset();
		postureComponent_->ResumeRegenPosture();
	}
	ctx_.isVulnerable = false;

	// BTの作り直しはOnStateChangedが行う
	TransitionTo(&stateNone_);
}

void EnemyStatusController::OnResurrected()
{
	// 崩れ/致命中でなければ何もしない(通常中に復活通知が来ても行動を中断しない)
	const IEnemyState* state = stateMachine_.Current();
	if (state != &stateBroken_ && state != &stateFatalized_) return;

	// 致命完了でLifeが消費され、Resurrectが来た(HealthComponent側で全回復済み)
	RecoverToNormal();
	if (behavior_) behavior_->OnResurrected(this);
}

void EnemyStatusController::OnDied()
{
	if (IsDead()) return;

	const bool byFatality = IsFatalizing();
	const float despawnDelay = behavior_ ? behavior_->GetDespawnDelay(this) : 1.5f;
	stateDead_.Setup(despawnDelay, sound_.death, byFatality);
	TransitionTo(&stateDead_);	// OnStateChangedでBehavior::OnDiedを呼ぶ
}

// --- 破棄 -----------------------------------------------------------------
void EnemyStatusController::RegisterOwnedObject(Handle<GameObject> obj)
{
	ownedObjects_.push_back(obj);
}

// 本体のディゾルブが消滅の時計。所有物(武器など)もディゾルブを持っていれば一緒に消す
bool EnemyStatusController::BeginDespawnDissolve()
{
	if (dissolve_ == nullptr) return false;
	dissolve_->Play();
	for (Handle<GameObject>& owned : ownedObjects_) {
		if (GameObject* obj = owned.Resolve()) {
			if (DissolveComponent* d = obj->GetComponent<DissolveComponent>()) d->Play();
		}
	}
	return true;
}
bool EnemyStatusController::IsDespawnDissolveFinished() const
{
	return dissolve_ == nullptr || dissolve_->IsFullyDissolved();
}
void EnemyStatusController::RequestDespawn()
{
	telegraph_.Stop();

	const SceneContext* context = GetOwner()->GetContext();
	if (context == nullptr || context->objectManager == nullptr) return;

	for (Handle<GameObject>& owned : ownedObjects_) {
		if (GameObject* obj = owned.Resolve()) {
			context->objectManager->Destroy(obj);
		}
	}
	context->objectManager->Destroy(GetOwner());
}
