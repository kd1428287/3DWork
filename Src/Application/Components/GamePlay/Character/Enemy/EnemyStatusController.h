#pragma once
#include <optional>
#include <random>
#include "Application/Definitions/Character/Enemy/EnemyAIData.h"
#include "Application/Definitions/Character/Enemy/EnemyStatusControllerConfig.h"
#include "Application/Definitions/Character/Enemy/EnemyJudgeData.h"
#include "Application/Definitions/Character/Enemy/EnemyCombatBehaviorDefinition.h"
#include "Application/Definitions/Character/Enemy/EnemyDefinitionSplit.h"
#include "Application/Definitions/Character/Enemy/EnemyBlackboardKeys.h"
#include "../../../Tags/IMovementSource.h"
#include "../../../Tags/IHitReactionQuery.h"

#include "Application/Definitions/Character/Enemy/IEnemyBehavior.h"
#include "Application/Definitions/Character/Common/BehaviorTree/IBTNode.h"
#include "Application/Definitions/Character/Common/BehaviorTree/Blackboard.h"
#include "Application/Definitions/Character/Common/BehaviorTree/BTNodeStatus.h"
#include "Application/Definitions/Character/Common/BehaviorTree/BTComposite.h"
#include "Application/Definitions/Character/Common/BehaviorTree/BTCondition.h"
#include "Application/Definitions/Character/Common/BehaviorTree/BTOneShotAnimationAction.h"
#include "Application/Components/GamePlay/Character/Judge/IActionHost.h"
#include "Application/Components/GamePlay/Character/Judge/IJudgeSensors.h"
#include "Application/Components/GamePlay/Character/Judge/Enemy/EnemyJudge.h"
#include "Application/Components/GamePlay/Character/Common/CombatStateUtil.h"
#include "IEnemyState.h"
#include "EnemyStateContext.h"
#include "EnemySoundData.h"
#include "EnemyStateAttack.h"
#include "EnemyStateReaction.h"
#include "EnemyStateBroken.h"
#include "EnemyStateFatalized.h"
#include "EnemyStateDead.h"
#include "EnemyReactionQueue.h"
#include "EnemyTelegraphEffect.h"
#include "EnemyTrace.h"
#include "../Common/AttackSourceComponent.h"
#include "../Common/PostureComponent.h"
#include "../Common/HealthComponent.h"
#include "../Common/LifeComponent.h"
#include "../Common/WeaponSetComponent.h"
#include "../Common/HitReactionComponent.h"
#include "../Common/ISyncroAnimation.h"

#include "../../../Physics/Movement/MovementComponent.h"
#include "../../../Physics/Collision/ColliderComponent.h"
#include "../../../Graphics/Animation/FacingDirectionComponent.h"
#include "../../../Graphics/Render/Mod/DissolveComponent.h"
#include "../../../Graphics/Animation/ModelAnimatorComponent.h"
#include "../../../Graphics/Effect/WindShellComponent.h"

#include "Application/Core/EventBus/Events/CombatEvents.h"
#include "Application/Core/EventBus/Events/DebugEvents.h"

// 敵の実行側。判断層(EnemyJudge)に対するIActionHost/IJudgeSensorsの実装であり、
// 行動ステート(None/Attack/Reaction/Broken/Fatalized/Dead)の遷移と、被弾・致命の窓口になる。
// ステートはEnemyStateContext(ctx_)だけを見て動く。
// 生成はPlayerStatusControllerと同じく、GameObject*だけで作ってSetConfig()/SetBehavior()で設定を渡す。
class EnemyStatusController : public ComponentBase, public IMovementSource, public IHitReactionQuery, public ISyncroAnimation,
	private IActionHost, private IJudgeSensors, private IEnemyStateRequester
{
public:
	using Config = EnemyStatusControllerConfig;

	explicit EnemyStatusController(GameObject* owner);

	// 敵データを受け取り、判断用/実行用/移動アニメに分けて保持する。Awake前に呼ぶ(判断層がjudgeData_を参照している)。
	void SetConfig(const Config& config);
	// 行動ロジック(Warrock等)を設定する。Awake前に呼ぶ。
	void SetBehavior(std::unique_ptr<IEnemyBehavior> behavior);

	// 前後比較用: 以降に生成する敵の乱数をseed+通し番号で初期化する。
	static void SetDebugSeed(uint32_t seed);

	// --- ライフサイクル ---
	void Awake() override;
	void OnDestroy() override;
	void Update(float deltaTime) override;

	// --- IMovementSource ---
	Math::Vector3 GetDesiredVelocity() override;

	// --- IHitReactionQuery ---
	bool IsGuarding() const override;
	bool IsHyperArmor() const override;
	bool IsInParryWindow() const override;
	void NotifyParrySuccess() override;
	void NotifyGuardHit() override;
	void EnterStagger(bool isLarge) override;
	// 体幹崩壊は自分(Broken状態)で扱うため、HitReactionComponentの暫定Resetを止める。
	bool HandlesPostureBreak() const override { return true; }

	// --- ISyncroAnimation ---
	// 崩れ中(Broken)のみ有効。Fatalizedへ入り、被致命アニメを再生する。
	void NotifyLethalAnimation() override;
	bool CanBeFatalized() const override;
	const FatalityData* GetFatalityData() const override;
	float GetFatalityDuration() const override;
	void NotifyFatalityInterrupted() override;

	// --- 戦闘状態 ---
	CombatState GetCombatState() const;
	bool IsDead() const { return GetCombatState() == CombatState::Dead; }
	// 致命中か
	bool IsFatalizing() const { return stateMachine_.Current() == &stateFatalized_; }
	// 致命で倒されたか(死亡演出の切り替えなどBehaviorが参照する。死亡後に有効)
	bool DiedByFatality() const { return stateDead_.ByFatality(); }

	// --- 崩れ(Broken) ---
	// 体幹MAX(byHealth=false)かHP0(byHealth=true)で崩れ状態へ入る。崩れ/致命/死亡中は何もしない。
	void EnterBroken(bool byHealth);

	// --- データ/Blackboard ---
	// 実行側の敵データ(反応のキー・演出クリップなど)。
	const EnemyCombatBehaviorDefinition& GetCombat() const;
	// 判断層のBlackboardへの転送(外部の読み取り用)。
	Blackboard& GetBlackboard();
	const Blackboard& GetBlackboard() const;

	Math::Vector3 GetPosition() const;

	// --- 索敵(判断層の値を読むだけ) ---
	bool HasTarget() const;
	float DistanceToTarget() const;
	bool IsTargetInAttackRange() const;
	bool IsTargetInGapCloserRange() const;
	Math::Vector3 GetTargetPositionOrSelf() const;
	bool IsAttackOnCooldown() const;

	// --- 反応(割り込み演出) ---
	// 保留へ登録する。優先度の解決はEnemyReactionQueue、再生は判断層からの要求を経てEnemyStateReactionが行う。
	void RequestReaction(const std::string& oneShotAnimationKey, ReactionPriority priority);
	void ClearPendingReaction();

	// --- 移動 ---
	// velocityには正規化済みの方向のみ渡す。大きさはSetMovementSpeed()で設定する。
	void SetDesiredVelocity(const Math::Vector3& velocity);
	void StopMovement();
	void SetMovementSpeed(float speed);

	// --- 向き ---
	void FaceHorizontalTarget(const Math::Vector3& targetPosition);
	// 毎フレーム呼んで目標方向を更新する。FacingDirectionComponentが無ければ瞬時に正対する。
	void FaceTargetSmoothly(const Math::Vector3& targetPosition, float turnSpeed);
	// FaceTargetSmoothly()の追従を止め、移動方向への自動追従へ戻す。
	void StopFacingTarget();

	// --- アニメーション ---
	// 敵のアニメ再生はこの1本に統一する。
	void PlayAnimation(const MotionClipData& clip);

	// --- 武器 ---
	// weaponSet_取得前(Awake前)に呼ばれた場合はpendingWeapons_へ溜め、Awake()で登録する。
	void SetWeapon(const std::string& slot, Handle<WeaponComponent> weapon);

	// --- 効果音 ---
	const EnemySoundData& GetSoundData() const;
	void SetSoundData(const EnemySoundData& sound);
	void PlaySE(const std::string& id) const;

	// --- 体幹 ---
	PostureComponent* GetPostureComponent() const;

	// --- 破棄 ---
	void RegisterOwnedObject(Handle<GameObject> obj);
	// IEnemyStateRequester。死亡後の猶予が尽きた時にDeadステートが呼ぶ。
	void RequestDespawn() override;

private:
	// --- IActionHost(判断層からの窓口) ---
	using IActionHost::Request;
	ActionTicket Request(const AttackRequest& request) override;
	ActionTicket Request(const ReactionRequest& request) override;
	bool CanRequest(const AttackRequest& request) const override;
	void Cancel(ActionTicket ticket) override;
	ActionResult Query(ActionTicket ticket) const override;
	ActionPhaseInfo CurrentPhase() const override;
	void SetMoveIntent(const MoveIntent& intent) override;

	// --- IJudgeSensors ---
	Math::Vector3 SelfPosition() const override;
	bool TryGetTargetPosition(Math::Vector3& out) const override;
	bool IsActionPermitted(ActionKind kind) const override;
	const ReactionRequest* PendingReaction() const override;
	float Random01() const override;

	// --- IEnemyStateRequester(ステートからの窓口) ---
	void ChangeStateToNone() override;
	ActionResult LeaveResult() const override { return leaveResult_; }
	bool ShouldTraceLeave() const override { return traceLeave_; }
	void RecoverFromBroken() override;
	bool BeginDespawnDissolve() override;
	bool IsDespawnDissolveFinished() const override;

	TransformComponent* FindPlayerTransform() const;
	// 判断層の索敵結果をステートの共有コンテキストへ写す。
	void SyncTarget();
	bool IsDown() const { return IsDownState(GetCombatState()); }

	// --- 遷移(遷移後の副作用はOnStateChangedへ集める) ---
	void TransitionTo(IEnemyState* next);
	void ForceTransitionTo(IEnemyState* next);
	void OnStateChanged(IEnemyState* prev, IEnemyState* next);
	// 実行中の行動を中断してNoneへ戻る(チケットはInterrupted)。
	void CancelToNone();
	// 体幹を戻してNoneへ復帰する(崩れの時間切れ・復活で共用)。
	void RecoverToNormal();

	void OnAttackDeflected(const Events::AttackDeflected& e);
	void OnAttackHit(const Events::AttackHit& e);
	void OnDied();
	void OnResurrected();
	void ApplyRootMotion();

	static constexpr const char* kMainWeaponSlot = "Main";

	// 宣言順がメンバ初期化順(judge_はjudgeData_とbehavior_の後、実行部品はjudge_の後)。
	EnemyJudgeData judgeData_;
	EnemyCombatBehaviorDefinition combat_;
	EnemyMovementAnimationData movement_;
	EnemySoundData sound_;
	std::unique_ptr<IEnemyBehavior> behavior_;
	EnemyJudge judge_;
	EnemyReactionQueue reactionQueue_;
	EnemyTelegraphEffect telegraph_;

	// ステートが見る共有コンテキスト。コンポーネント束と共有フラグを持つ。
	EnemyStateContext ctx_;

	// 行動ステート。チケットの結果は、ステートを離れる時(Exit)に確定する。
	StateMachine<EnemyStateContext, IEnemyState> stateMachine_;
	EnemyStateNone stateNone_;
	EnemyStateAttack stateAttack_;
	EnemyStateReaction stateReaction_;
	EnemyStateBroken stateBroken_;
	EnemyStateFatalized stateFatalized_;
	EnemyStateDead stateDead_;
	ActionResult leaveResult_ = ActionResult::Interrupted;
	bool traceLeave_ = true;

	TransformComponent* transform_ = nullptr;
	MovementComponent* movementComponent_ = nullptr;
	ModelAnimatorComponent* modelAnimatorComponent_ = nullptr;
	PostureComponent* postureComponent_ = nullptr;
	HealthComponent* healthComponent_ = nullptr;
	LifeComponent* lifeComponent_ = nullptr;
	FacingDirectionComponent* facingDirectionComponent_ = nullptr;
	DissolveComponent* dissolve_ = nullptr;	// 任意。無ければ死亡時はすぐ破棄する
	WeaponSetComponent* weaponSet_ = nullptr;

	// weaponSet_取得前のSetWeapon()分の一時バッファ。Awake()で登録して空にする。
	std::vector<std::pair<std::string, Handle<WeaponComponent>>> pendingWeapons_;
	std::vector<Handle<GameObject>> ownedObjects_;

	bool attackAllowed_ = true;	// AttackPermissionChangedで切り替わる

	float frameDeltaTime_ = 0.0f;	// 要求の開始Tickを進めるために、今フレームのdtを持つ
	uint32_t nextTicketId_ = 1;

	// 乱数(判断層へはIJudgeSensors経由で渡す)。
	mutable std::mt19937 rng_;
	static inline std::optional<uint32_t> s_debugSeed_;
	static inline uint32_t s_spawnCounter_ = 0;

	ScopedSubscriber parrySucceededSubscriber_;
	ScopedSubscriber attackHitSubscriber_;
	ScopedSubscriber diedSubscriber_;
	ScopedSubscriber enemyKillSubscriber_;
	ScopedSubscriber downSubscriber_;
	ScopedSubscriber resurrectSubscriber_;
	ScopedSubscriber attackPermissionSubscriber_;
};
