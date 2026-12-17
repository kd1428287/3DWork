#include "EnemyAIController.h"
#include <cassert>
#include <cfloat>
#include <cmath>
#include "../Common/CharacterEvents.h"
#include "Application/Core/EventBus/Events/EffectEvents.h"
#include "Application/Core/EventBus/Events/AttackSpawnEvents.h"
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
EnemyAIController::EnemyAIController(GameObject* owner, const EnemyAIData& data, std::unique_ptr<IEnemyBehavior> behavior)
	: ComponentBase(owner), data_(data), behavior_(std::move(behavior)),
	judge_(data_, [this](EnemyJudge* judge) { return behavior_->BuildTree(judge); }),
	attackExecutor_(*this), reactionPlayer_(*this)
{
	attackExecutor_.SetComboPolicy(&judge_);

	const uint32_t index = s_spawnCounter_++;
	rng_.seed(s_debugSeed_.has_value() ? (*s_debugSeed_ + index) : std::random_device{}());
}

void EnemyAIController::OnDestroy()
{
	if (GameObject* anchor = telegraphAnchor_.Resolve()) {
		GetOwner()->GetContext()->objectManager->Destroy(anchor);
	}
}

void EnemyAIController::SetDebugSeed(uint32_t seed)
{
	s_debugSeed_ = seed;
	s_spawnCounter_ = 0;
}

void EnemyAIController::Awake()
{
	assert(data_.ValidateAttacks() && "EnemyAIData: attack idの重複、またはcomboLinksの参照先不在");
	assert(!HasEmptyAttackId(data_) && "EnemyAIData: attack idが空(技の要求はidで行う)");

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

void EnemyAIController::Update(float deltaTime)
{
	EnemyTrace::Tick(this);
	if (EnemyTrace::IsEnabled() && transform_ != nullptr) {
		const Math::Vector3 p = transform_->GetPosition();
		const Math::Quaternion q = transform_->GetRotation();
		EnemyTrace::Write(this, "POS %.3f %.3f %.3f ROT %.3f %.3f %.3f %.3f", p.x, p.y, p.z, q.x, q.y, q.z, q.w);
	}

	if (isDead_) {
		despawnTimer_ -= deltaTime;
		if (despawnTimer_ <= 0.0f) RequestDespawn();
		return;
	}

	// 崩れ/致命中は判断層を止める(演出はBehavior側のOnBroken/OnFatalizedが再生する)
	if (state_ != CombatState::Normal) {
		UpdateCombatState(deltaTime);
		ApplyRootMotion();	// 致命アニメがルートモーションを使う場合のため
		return;
	}

	frameDeltaTime_ = deltaTime;
	targetTransform_ = FindPlayerTransform();

	// 実行部品を先に進め、完了を同フレームの判断層が観測できるようにする
	attackExecutor_.Tick(deltaTime);
	reactionPlayer_.Tick(deltaTime);

	judge_.Tick(*this, *this, deltaTime);

	UpdateTelegraphEffect();
	ApplyRootMotion();
}

// --- IMovementSource ------------------------------------------------------
Math::Vector3 EnemyAIController::GetDesiredVelocity()
{
	return desiredVelocity_;
}

// --- IActionHost ----------------------------------------------------------
ActionTicket EnemyAIController::Request(const AttackRequest& request)
{
	if (!CanRequest(request)) {
		EnemyTrace::Write(this, "REQ attack id=%s rejected", request.attackId.c_str());
		return ActionTicket();
	}

	const uint32_t id = nextTicketId_++;
	EnemyTrace::Write(this, "REQ attack id=%s ticket=%u", request.attackId.c_str(), id);
	attackExecutor_.Start(*data_.FindAttack(request.attackId), frameDeltaTime_, id);
	return ActionTicket{ id };
}

ActionTicket EnemyAIController::Request(const ReactionRequest& request)
{
	if (isDead_ || state_ != CombatState::Normal) return ActionTicket();

	const uint32_t id = nextTicketId_++;
	if (!reactionPlayer_.Start(request, frameDeltaTime_, id)) {
		EnemyTrace::Write(this, "REQ reaction key=%s rejected", request.key.c_str());
		return ActionTicket();
	}
	EnemyTrace::Write(this, "REQ reaction key=%s ticket=%u", request.key.c_str(), id);

	// 反応は攻撃を中断する(旧BTのSelectorと同じく、反応の開始後に攻撃を止める)
	attackExecutor_.Abort();
	return ActionTicket{ id };
}

bool EnemyAIController::CanRequest(const AttackRequest& request) const
{
	return !isDead_ && state_ == CombatState::Normal
		&& !attackExecutor_.IsRunning() && !reactionPlayer_.IsPlaying()
		&& data_.FindAttack(request.attackId) != nullptr;
}

void EnemyAIController::Cancel(ActionTicket ticket)
{
	if (!ticket.IsValid()) return;
	if (ticket.id == attackExecutor_.Slot().id) attackExecutor_.Abort();
	else if (ticket.id == reactionPlayer_.Slot().id) reactionPlayer_.Abort();
}

// 現行のチケットでなければInterrupted(古いチケットの結果は保持しない)。
ActionResult EnemyAIController::Query(ActionTicket ticket) const
{
	if (!ticket.IsValid()) return ActionResult::Rejected;
	if (ticket.id == attackExecutor_.Slot().id) return attackExecutor_.Slot().result;
	if (ticket.id == reactionPlayer_.Slot().id) return reactionPlayer_.Slot().result;
	return ActionResult::Interrupted;
}

ActionPhaseInfo EnemyAIController::CurrentPhase() const
{
	if (attackExecutor_.IsRunning()) return { ActionKind::Attack, attackExecutor_.PhaseIndex(), attackExecutor_.Elapsed() };
	if (reactionPlayer_.IsPlaying()) return { ActionKind::Reaction, 0, reactionPlayer_.Elapsed() };
	return ActionPhaseInfo();
}

void EnemyAIController::SetMoveIntent(const MoveIntent& intent)
{
	if (intent.gait == Gait::Idle) {
		StopMovement();
		PlayAnimation(data_.movementAnimations.idle);
		return;
	}

	SetMovementSpeed(intent.speed);
	SetDesiredVelocity(intent.direction);
	PlayAnimation(intent.gait == Gait::Run ? data_.movementAnimations.run : data_.movementAnimations.walk);
}

// --- IJudgeSensors --------------------------------------------------------
Math::Vector3 EnemyAIController::SelfPosition() const
{
	return GetPosition();
}

bool EnemyAIController::TryGetTargetPosition(Math::Vector3& out) const
{
	if (targetTransform_ == nullptr || transform_ == nullptr) return false;
	out = targetTransform_->GetPosition();
	return true;
}

bool EnemyAIController::IsActionPermitted(ActionKind kind) const
{
	return kind != ActionKind::Attack || attackAllowed_;
}

const ReactionRequest* EnemyAIController::PendingReaction() const
{
	return reactionPlayer_.Pending();
}

float EnemyAIController::Random01() const
{
	// 上位24bitで0以上1未満にする
	const float value = static_cast<float>(rng_() >> 8) * (1.0f / 16777216.0f);
	EnemyTrace::Write(this, "RAND %.6f", value);
	return value;
}

// --- IHitReactionQuery ----------------------------------------------------
bool EnemyAIController::IsGuarding() const
{
	// 敵は能動ガードをしない。アーマーはIsHyperArmor()で扱う
	return false;
}

bool EnemyAIController::IsHyperArmor() const
{
	// ハイパーアーマー無しの敵は、攻撃中も常に被弾で怯む
	return data_.hyperArmor && !isVulnerable_;
}

bool EnemyAIController::IsInParryWindow() const
{
	return false;
}

void EnemyAIController::NotifyParrySuccess()
{
}

void EnemyAIController::NotifyGuardHit()
{
}

void EnemyAIController::EnterStagger(bool isLarge)
{
	if (state_ != CombatState::Normal) return;

	// 体幹崩壊は通常の怯みではなく崩れ(致命待ち)として扱う
	if (isLarge) {
		EnterBroken(false);
		return;
	}

	// スタン時間はBehavior側で決めるためdurationは0を渡す
	if (behavior_) behavior_->OnStaggered(this, false, 0.0f);
}

// --- ISyncroAnimation -----------------------------------------------------
void EnemyAIController::NotifyLethalAnimation()
{
	if (!CanBeFatalized()) return;

	state_ = CombatState::Fatalizing;
	fatalityTimer_ = data_.fatalityTimeoutSeconds;
	if (behavior_) behavior_->OnFatalized(this);
}

bool EnemyAIController::CanBeFatalized() const
{
	// 正対中は向きが変わるため、固定されるまで受け付けない
	return !isDead_ && state_ == CombatState::Broken && data_.fatality.has_value() && brokenTurnTimer_ <= 0.0f;
}

const FatalityData* EnemyAIController::GetFatalityData() const
{
	return data_.fatality.has_value() ? &*data_.fatality : nullptr;
}

// 被致命クリップの長さ。2者の同期はこれを基準にする。
float EnemyAIController::GetFatalityDuration() const
{
	const auto it = data_.oneShotAnimations.find("Fatalized");
	return (it != data_.oneShotAnimations.end()) ? it->second.duration : 0.0f;
}

// 致命が中断された。崩れへ戻り、崩れの残り時間が尽きるまで再び致命できる。
void EnemyAIController::NotifyFatalityInterrupted()
{
	if (isDead_ || state_ != CombatState::Fatalizing) return;

	state_ = CombatState::Broken;
	if (behavior_) behavior_->OnBroken(this, false);
}

// --- データ/Blackboard ----------------------------------------------------
const EnemyAIData& EnemyAIController::GetData() const
{
	return data_;
}

Blackboard& EnemyAIController::GetBlackboard()
{
	return judge_.GetBlackboard();
}

const Blackboard& EnemyAIController::GetBlackboard() const
{
	return judge_.GetBlackboard();
}

Math::Vector3 EnemyAIController::GetPosition() const
{
	return transform_ != nullptr ? transform_->GetPosition() : Math::Vector3::Zero;
}

// --- 索敵 -----------------------------------------------------------------
bool EnemyAIController::HasTarget() const
{
	return judge_.HasTarget();
}

float EnemyAIController::DistanceToTarget() const
{
	return judge_.DistanceToTarget();
}

bool EnemyAIController::IsTargetInAttackRange() const
{
	return judge_.IsTargetInAttackRange();
}

bool EnemyAIController::IsTargetInGapCloserRange() const
{
	return judge_.IsTargetInGapCloserRange();
}

bool EnemyAIController::IsAttackOnCooldown() const
{
	return judge_.IsAttackOnCooldown();
}

Math::Vector3 EnemyAIController::GetTargetPositionOrSelf() const
{
	if (HasTarget() && targetTransform_ != nullptr) return targetTransform_->GetPosition();
	return GetPosition();
}

TransformComponent* EnemyAIController::FindPlayerTransform() const
{
	const SceneContext* context = GetOwner()->GetContext();
	if (context == nullptr) return nullptr;

	// SceneContext::player(PlayerComponentが自己登録する弱参照)経由で取得する
	GameObject* player = context->player.Resolve();
	return (player != nullptr) ? player->GetComponent<TransformComponent>() : nullptr;
}

// --- 反応 -----------------------------------------------------------------
void EnemyAIController::RequestReaction(const std::string& oneShotAnimationKey, ReactionPriority priority)
{
	reactionPlayer_.Request(oneShotAnimationKey, priority);
}

void EnemyAIController::ClearPendingReaction()
{
	reactionPlayer_.ClearPending();
}

// --- 移動 -----------------------------------------------------------------
void EnemyAIController::SetDesiredVelocity(const Math::Vector3& velocity)
{
	if (EnemyTrace::IsEnabled() &&
		(std::abs(velocity.x - desiredVelocity_.x) > 1e-3f || std::abs(velocity.z - desiredVelocity_.z) > 1e-3f)) {
		EnemyTrace::Write(this, "VEL %.2f %.2f", velocity.x, velocity.z);
	}
	desiredVelocity_ = velocity;
}

void EnemyAIController::StopMovement()
{
	SetDesiredVelocity(Math::Vector3::Zero);
}

void EnemyAIController::SetMovementSpeed(float speed)
{
	if (movementComponent_ != nullptr) movementComponent_->SetSpeed(speed);
}

void EnemyAIController::ApplyRootMotion()
{
	if (modelAnimatorComponent_ == nullptr || transform_ == nullptr) return;

	const Math::Vector3 localDelta = modelAnimatorComponent_->ConsumeRootMotionDelta();
	if (localDelta.LengthSquared() <= 0.0f) return;

	transform_->Translate(Math::Vector3::Transform(localDelta, transform_->GetRotation()));
}

// --- 向き -----------------------------------------------------------------
void EnemyAIController::FaceHorizontalTarget(const Math::Vector3& targetPosition)
{
	if (transform_ == nullptr) return;

	Math::Vector3 dir = targetPosition - transform_->GetPosition();
	dir.y = 0.0f;
	if (dir.LengthSquared() < 1e-6f) return;
	dir.Normalize();

	const float yaw = std::atan2(-dir.x, -dir.z);
	transform_->SetRotation(Math::Quaternion::CreateFromAxisAngle(Math::Vector3::Up, yaw));
}

void EnemyAIController::FaceTargetSmoothly(const Math::Vector3& targetPosition, float turnSpeed)
{
	if (transform_ == nullptr) return;
	if (facingDirectionComponent_ == nullptr) {
		FaceHorizontalTarget(targetPosition);
		return;
	}

	Math::Vector3 dir = targetPosition - transform_->GetPosition();
	dir.y = 0.0f;
	if (dir.LengthSquared() < 1e-6f) return;
	dir.Normalize();

	// 移動アニメで自動追従が止まったままの場合があるため、明示的に有効へ戻す
	facingDirectionComponent_->SetUpdateEnabled(true);
	facingDirectionComponent_->SetTargetOverrideDirection(dir, turnSpeed);
}

void EnemyAIController::StopFacingTarget()
{
	if (facingDirectionComponent_ != nullptr) {
		facingDirectionComponent_->ClearTargetOverrideDirection();
	}
}

// --- アニメーション -------------------------------------------------------
void EnemyAIController::PlayAnimation(const MotionClipData& clip)
{
	if (clip.animationName != currentAnimationName_) EnemyTrace::Write(this, "ANIM %s", clip.animationName.c_str());
	currentAnimationName_ = clip.animationName;
	if (modelAnimatorComponent_ != nullptr) modelAnimatorComponent_->Play(clip);
	// ルートモーション中は向きの自動追従を止める
	if (facingDirectionComponent_ != nullptr) facingDirectionComponent_->SetUpdateEnabled(!clip.useRootMotion);
}

// --- 武器 -----------------------------------------------------------------
void EnemyAIController::SetWeapon(const std::string& slot, Handle<WeaponComponent> weapon)
{
	if (weaponSet_ != nullptr) {
		weaponSet_->RegisterWeapon(slot, weapon);
	}
	else {
		// Prefab生成時はAwake前に呼ばれるため、一時バッファへ溜める
		pendingWeapons_.emplace_back(slot, weapon);
	}
}

void EnemyAIController::SetWeaponHitBoxEnabled(const std::vector<std::string>& slots, bool enabled)
{
	EnemyTrace::Write(this, "HITBOX %d", enabled ? 1 : 0);
	if (weaponSet_ != nullptr) weaponSet_->SetHitBoxEnabled(slots, enabled);
}

void EnemyAIController::SetWeaponTrailEmitting(const std::vector<std::string>& slots, bool emitting)
{
	EnemyTrace::Write(this, "TRAIL %d", emitting ? 1 : 0);
	if (weaponSet_ != nullptr) weaponSet_->SetTrailEmitting(slots, emitting);
}

void EnemyAIController::SetWeaponWindEmitting(const std::vector<std::string>& slots, bool emitting, const std::string& preset)
{
	if (weaponSet_ == nullptr) return;
	if (emitting && preset.empty()) return;
	EnemyTrace::Write(this, "WIND %d", emitting ? 1 : 0);

	for (const std::string& slot : slots) {
		WeaponComponent* weapon = weaponSet_->GetWeapon(slot);
		if (weapon == nullptr) continue;

		WindShellComponent* wind = weapon->GetOwner()->GetComponent<WindShellComponent>();
		if (wind == nullptr) continue;

		if (emitting) {
			wind->SetPreset(preset);
			wind->Play();
		}
		else {
			wind->Stop();
		}
	}

	if (emitting) windSlots_ = slots;
	else windSlots_.clear();
}

void EnemyAIController::ApplyAttackData(const AttackData& attack)
{
	if (weaponSet_ == nullptr) return;
	weaponSet_->SetAttackDamageData(attack.weaponSlots, attack.damageData);
	for (const std::string& slot : attack.weaponSlots) {
		if (WeaponComponent* weapon = weaponSet_->GetWeapon(slot)) {
			weapon->SetAttackVisualData(attack.visualData);
		}
	}
}

void EnemyAIController::SetVulnerable(bool vulnerable)
{
	if (isVulnerable_ != vulnerable) EnemyTrace::Write(this, "VULNERABLE %d", vulnerable ? 1 : 0);
	isVulnerable_ = vulnerable;
}

// --- 予備動作エフェクト ---------------------------------------------------
void EnemyAIController::PlayTelegraphEffect(const EnemyAttackTelegraphData& data, float convergeDuration)
{
	EnemyTrace::Write(this, "TELEGRAPH_PLAY %.3f", convergeDuration);

	// 判定発生までの残り時間を通知する(エフェクトの有無によらず発行する)
	Events::AttackImminent imminent;
	imminent.timeUntilActive = convergeDuration;
	GetOwner()->GetLocalEventBus().Publish(imminent);

	if (data.effectName.empty() || transform_ == nullptr) return;

	StopTelegraphEffect();	// 二重再生防止
	telegraphData_ = data;

	// エフェクトが追従する目印。更新中の生成になるため遅延追加で作る
	GameObject* anchor = telegraphAnchor_.Resolve();
	if (anchor == nullptr) {
		anchor = GetOwner()->GetContext()->objectManager->InstantiateDeferred("TelegraphAnchor");
		anchor->AddComponent<TransformComponent>();
		telegraphAnchor_ = Handle<GameObject>(anchor);
	}

	const Math::Vector3 position = ComputeTelegraphPosition();
	anchor->GetComponent<TransformComponent>()->SetPosition(position);
	telegraphActive_ = true;

	// 粒子の発生を収束時間の何割へばらけさせるか(収束時刻は全粒子で共通)
	constexpr float kTelegraphSpawnSpread = 0.7f;
	Events::PlayEffect e;
	e.name = data.effectName;
	e.position = position;
	e.follow = telegraphAnchor_;
	e.convergeDuration = convergeDuration;
	e.spawnSpread = kTelegraphSpawnSpread;
	GetOwner()->GetSceneEventBus().Publish(e);
}

void EnemyAIController::UpdateTelegraphEffect()
{
	if (!telegraphActive_ || transform_ == nullptr) return;
	if (GameObject* anchor = telegraphAnchor_.Resolve()) {
		anchor->GetComponent<TransformComponent>()->SetPosition(ComputeTelegraphPosition());
	}
}

void EnemyAIController::FinishTelegraphEffect()
{
	if (!telegraphActive_) return;
	EnemyTrace::Write(this, "TELEGRAPH_FINISH");
	// 追従エフェクトは寿命で自動終了するためStopしない(目印の更新だけ止める)
	Events::PublishPlayEffect(GetOwner()->GetSceneEventBus(), "Star", ComputeTelegraphPosition());
	telegraphActive_ = false;
}

void EnemyAIController::StopTelegraphEffect()
{
	if (!telegraphActive_) return;
	EnemyTrace::Write(this, "TELEGRAPH_STOP");
	Events::PublishStopEffect(GetOwner()->GetSceneEventBus(), telegraphAnchor_, telegraphData_.effectName, true);
	telegraphActive_ = false;
}

Math::Vector3 EnemyAIController::ComputeTelegraphPosition() const
{
	return ComputeAnchorPosition(telegraphData_.anchorSlot, telegraphData_.offset);
}

Math::Vector3 EnemyAIController::ComputeAnchorPosition(const std::string& slot, const Math::Vector3& offset) const
{
	// 基準はslotの武器位置。見つからなければルート位置
	Math::Vector3 basePos = transform_->GetPosition();
	if (!slot.empty() && weaponSet_ != nullptr) {
		if (WeaponComponent* weapon = weaponSet_->GetWeapon(slot)) {
			if (TransformComponent* weaponTf = weapon->GetTransform()) {
				basePos = weaponTf->GetPosition();
			}
		}
	}
	// offsetは敵の向きに合わせて回す
	return basePos + Math::Vector3::Transform(offset, transform_->GetRotation());
}

void EnemyAIController::SpawnAttackObject(const AttackSpawnData& spawn, const AttackData& attack)
{
	Events::SpawnAttack e;
	e.prefab = spawn.prefab;
	e.position = ComputeAnchorPosition(spawn.anchorSlot, spawn.offset);
	e.rotation = transform_->GetRotation();
	e.owner = Handle<GameObject>(GetOwner());
	e.damageData = attack.damageData;
	e.visualData = attack.visualData;
	GetOwner()->GetSceneEventBus().Publish(e);

	if (!spawn.effectName.empty()) {
		Events::PublishPlayEffect(GetOwner()->GetSceneEventBus(), spawn.effectName, e.position);
	}
}

// --- 効果音 ---------------------------------------------------------------
const EnemySoundData& EnemyAIController::GetSoundData() const
{
	return sound_;
}

void EnemyAIController::SetSoundData(const EnemySoundData& sound)
{
	sound_ = sound;
}

void EnemyAIController::PlaySE(const std::string& id) const
{
	if (id.empty()) return;
	Events::PublishSoundPlayEvent(*GlobalEventBus::Instance(), id);
}

void EnemyAIController::PlayAttackSwingSE() const
{
	EnemyTrace::Write(this, "SE_SWING");
	PlaySE(sound_.attackSwing);
}

// --- 体幹 -----------------------------------------------------------------
PostureComponent* EnemyAIController::GetPostureComponent() const
{
	return postureComponent_;
}

// --- 死亡・破棄 -----------------------------------------------------------
void EnemyAIController::RegisterOwnedObject(Handle<GameObject> obj)
{
	ownedObjects_.push_back(obj);
}

void EnemyAIController::OnAttackDeflected(const Events::AttackDeflected& e)
{
	if (state_ != CombatState::Normal) return;

	// 体幹の加算(NotifyAttacker)と崩しの判定(HitReactionComponent::OnDeflected)は向こうが行う
	if (behavior_) behavior_->OnAttackDeflected(this, e);
}

void EnemyAIController::OnAttackHit(const Events::AttackHit& e)
{
	if (isDead_ || state_ != CombatState::Normal || !isInterruptible_ || !e.damageData.canInterrupt) return;

	isInterruptible_ = false;	// 1回の溜めにつき1度だけ中断する
	if (behavior_) behavior_->OnAttackInterrupted(this);
}

// --- 崩れ(Broken) / 致命(Fatalizing) --------------------------------------
void EnemyAIController::EnterBroken(bool byHealth)
{
	// 既にBroken/Fatalizingなら何もしない(HP0が重なってもLife消費は致命完了で1回だけ)
	if (isDead_ || state_ != CombatState::Normal) return;
	EnemyTrace::Write(this, "BROKEN byHealth=%d", byHealth ? 1 : 0);

	state_ = CombatState::Broken;
	brokenTimer_ = data_.brokenDurationSeconds;

	AbortCurrentAction();
	if (postureComponent_ != nullptr) postureComponent_->StopRegenPosture();
	judge_.GetBlackboard().SetBool(EnemyBlackboardKeys::IsBroken, true);

	// 致命できる敵は、崩れに入った直後にプレイヤーへ正対し、その後は向きを固定する
	// (致命の位置合わせが敵の向きを基準にするため、向きを毎回揃える)
	brokenTurnTimer_ = 0.0f;
	if (data_.fatality.has_value() && data_.fatality->turnToTargetSeconds > 0.0f && HasTarget()) {
		brokenTurnTimer_ = data_.fatality->turnToTargetSeconds;
		FaceTargetSmoothly(GetTargetPositionOrSelf(), 6.0f / brokenTurnTimer_);	// 時間内にほぼ正対し終える速さ
	}

	if (behavior_) behavior_->OnBroken(this, byHealth);
}

void EnemyAIController::AbortCurrentAction()
{
	// 攻撃と反応の実行部品を止める(攻撃中の怯み無効フラグもここで戻る)
	attackExecutor_.Abort();
	reactionPlayer_.Abort();

	StopMovement();
	StopFacingTarget();
	StopTelegraphEffect();
	SetWeaponWindEmitting(std::vector<std::string>(windSlots_), false);
	if (weaponSet_ != nullptr) weaponSet_->StopAllAttacks();	// 判定とTrailが残らないように
	isVulnerable_ = true;	// ハイパーアーマー解除
	isInterruptible_ = false;
}

void EnemyAIController::UpdateCombatState(float deltaTime)
{
	if (state_ == CombatState::Broken) {
		if (brokenTurnTimer_ > 0.0f) {
			brokenTurnTimer_ -= deltaTime;
			if (brokenTurnTimer_ <= 0.0f) StopFacingTarget();	// 以降、崩れ中は向きを変えない
		}

		brokenTimer_ -= deltaTime;
		if (brokenTimer_ <= 0.0f) RecoverFromBroken();
	}
	else if (state_ == CombatState::Fatalizing) {
		// 保険: プレイヤー側がFatalityFinishedを送らなかった場合に自分で発行する
		fatalityTimer_ -= deltaTime;
		if (fatalityTimer_ <= 0.0f) {
			fatalityTimer_ = FLT_MAX; // 1回だけ発行する
			GetOwner()->GetLocalEventBus().Publish(Events::FatalityFinished());
		}
	}
}

void EnemyAIController::RecoverFromBroken()
{
	// HP0のまま崩れていた場合は少し戻す(SetCurrentはdied_を解除し、復活側でDownは再発行しない)
	if (healthComponent_ != nullptr && healthComponent_->IsDead()) {
		healthComponent_->SetCurrent(healthComponent_->GetMax() * data_.brokenTimeoutHealRatio);
	}
	EnterNormal();
}

void EnemyAIController::OnResurrected()
{
	// 致命完了でLifeが消費され、Resurrectが来た(HealthComponent側で全回復済み)
	EnterNormal();
	if (behavior_) behavior_->OnResurrected(this);
}

void EnemyAIController::EnterNormal()
{
	EnemyTrace::Write(this, "NORMAL");
	state_ = CombatState::Normal;
	judge_.GetBlackboard().SetBool(EnemyBlackboardKeys::IsBroken, false);

	if (postureComponent_ != nullptr) {
		postureComponent_->Reset();
		postureComponent_->ResumeRegenPosture();
	}
	isVulnerable_ = false;

	// 中断したBTノードの状態を引きずらないよう作り直す
	judge_.BuildTree();
}

void EnemyAIController::OnDied()
{
	if (isDead_) return;
	isDead_ = true;

	StopTelegraphEffect();
	SetWeaponWindEmitting(std::vector<std::string>(windSlots_), false);
	despawnTimer_ = behavior_ ? behavior_->GetDespawnDelay(this) : 1.5f;

	PlaySE(sound_.death);

	StopMovement();
	if (movementComponent_ != nullptr) movementComponent_->SetEnabled(false);
	if (ColliderComponent* collider = GetOwner()->GetComponent<ColliderComponent>()) {
		collider->SetEnabled(false);
	}

	if (behavior_) behavior_->OnDied(this);
}

void EnemyAIController::RequestDespawn()
{
	StopTelegraphEffect();

	const SceneContext* context = GetOwner()->GetContext();
	if (context == nullptr || context->objectManager == nullptr) return;

	for (Handle<GameObject>& owned : ownedObjects_) {
		if (GameObject* obj = owned.Resolve()) {
			context->objectManager->Destroy(obj);
		}
	}
	context->objectManager->Destroy(GetOwner());
}