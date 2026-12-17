#pragma once
#include <optional>
#include <random>
#include "Application/Definitions/Character/Enemy/EnemyAIData.h"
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
#include "IEnemyState.h"
#include "EnemyStateAttack.h"
#include "EnemyReactionQueue.h"
#include "EnemyStateReaction.h"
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
#include "../../../Graphics/Animation/ModelAnimatorComponent.h"
#include "../../../Graphics/Effect/WindShellComponent.h"

#include "Application/Core/EventBus/Events/CombatEvents.h"
#include "Application/Core/EventBus/Events/DebugEvents.h"

// 効果音ID(論理IDまたはファイルパス)。空なら鳴らさない。
// 被弾/ブロックのSEは攻撃側のAttackVisualData(SEName)で指定する。
struct EnemySoundData
{
	std::string attackSwing;	// 攻撃判定の発生時
	std::string roar = "Asset/Sounds/Game/Roar.wav";	// 咆哮(Behaviorから使う)
	std::string death;
};

// 敵の実行側。判断層(EnemyJudge)に対するIActionHost/IJudgeSensorsの実装であり、
// 攻撃・反応の実行、武器・被弾・アニメ等のコンポーネントへの窓口になる。
// 被弾処理はHitReactionComponentへ委譲し、IsHyperArmor()はRecovery(隙)以外をハイパーアーマー扱いにする。
// Prefab生成はComponentRegistrations.cppのBuildEnemyAIControllerが担当する
// (ctor引数が多くT::Config+Add<T>()方式に乗らないため)。
class EnemyAIController : public ComponentBase, public IMovementSource, public IHitReactionQuery, public ISyncroAnimation,
	private IActionHost, private IJudgeSensors
{
public:
	EnemyAIController(GameObject* owner, const EnemyAIData& data, std::unique_ptr<IEnemyBehavior> behavior);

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
	// 崩れ中(Broken)のみ有効。Fatalizingへ入り、被致命アニメを再生する。
	void NotifyLethalAnimation() override;
	bool CanBeFatalized() const override;
	const FatalityData* GetFatalityData() const override;
	float GetFatalityDuration() const override;
	void NotifyFatalityInterrupted() override;

	// 致命中か(死亡演出の切り替えなどBehaviorが参照する)
	bool IsFatalizing() const { return state_ == CombatState::Fatalizing; }

	// --- 崩れ(Broken) ---
	// 体幹MAX(byHealth=false)かHP0(byHealth=true)で崩れ状態へ入る。Normal以外では何もしない。
	void EnterBroken(bool byHealth);

	// --- データ/Blackboard ---
	const EnemyAIData& GetData() const;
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

	// --- 行動ステートからの窓口 ---
	// 行動が自然終了してNoneへ戻る(チケットはCompleted)。ステートのUpdateから呼ぶ。
	void ChangeStateToNone();
	// ステートのExit()が参照する。離れた理由に応じたチケットの結果と、結果ログを出すか。
	ActionResult LeaveResult() const { return leaveResult_; }
	bool ShouldTraceLeave() const { return traceLeave_; }
	EnemyReactionQueue& ReactionQueue() { return reactionQueue_; }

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
	void SetWeaponHitBoxEnabled(const std::vector<std::string>& slots, bool enabled);
	// Trailを持たない部位では何もしない。
	void SetWeaponTrailEmitting(const std::vector<std::string>& slots, bool emitting);
	// 開始はpresetが空なら何もしない。WindShellComponentの無い部位は無視する。
	void SetWeaponWindEmitting(const std::vector<std::string>& slots, bool emitting, const std::string& preset = "");
	// ダメージと演出のデータを、その技のweaponSlotsの武器へ渡す。
	void ApplyAttackData(const AttackData& attack);
	// 独立した攻撃判定の生成を依頼する(実体はAttackSpawnServiceが作る)。
	void SpawnAttackObject(const AttackSpawnData& spawn, const AttackData& attack);
	// Recoveryフェーズ(隙)中はtrue。攻撃エグゼキュータが書き換える。
	void SetVulnerable(bool vulnerable);
	// Windup/Active中はtrue。通常被弾の怯みを無視する判定に使う(攻撃エグゼキュータが書き換える)。
	void SetAttackCommitted(bool committed)
	{
		if (isAttackCommitted_ != committed) EnemyTrace::Write(this, "COMMITTED %d", committed ? 1 : 0);
		isAttackCommitted_ = committed;
	}
	bool IsAttackCommitted() const { return isAttackCommitted_; }
	// 中断可能な溜め中はtrue。canInterruptの攻撃を受けると攻撃を中断する(攻撃エグゼキュータが書き換える)。
	void SetInterruptible(bool interruptible)
	{
		if (isInterruptible_ != interruptible) EnemyTrace::Write(this, "INTERRUPTIBLE %d", interruptible ? 1 : 0);
		isInterruptible_ = interruptible;
	}

	// --- 予備動作エフェクト ---
	EnemyTelegraphEffect& Telegraph() { return telegraph_; }

	// --- 効果音 ---
	const EnemySoundData& GetSoundData() const;
	void SetSoundData(const EnemySoundData& sound);
	void PlaySE(const std::string& id) const;
	void PlayAttackSwingSE() const;

	// --- 体幹 ---
	PostureComponent* GetPostureComponent() const;

	// --- 死亡 ---
	bool IsDead() { return isDead_; }
	void RequestDespawn();
	void RegisterOwnedObject(Handle<GameObject> obj);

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

	TransformComponent* FindPlayerTransform() const;
	// 実行中の行動を中断してNoneへ戻る(チケットはInterrupted)。
	void CancelToNone();
	void OnAttackDeflected(const Events::AttackDeflected& e);
	void OnAttackHit(const Events::AttackHit& e);
	void OnDied();
	void ApplyRootMotion();

	// --- 崩れ/致命の状態管理 ---
	enum class CombatState { Normal, Broken, Fatalizing };
	void UpdateCombatState(float deltaTime);
	// 実行中の攻撃などの副作用(移動/エフェクト/ハイパーアーマー)を止める
	void AbortCurrentAction();
	// 崩れのタイムアウト: 体幹Reset、HP0ならHPを少し戻してNormalへ
	void RecoverFromBroken();
	// 致命完了→Life消費→Resurrect
	void OnResurrected();
	void EnterNormal();

	static constexpr const char* kMainWeaponSlot = "Main";

	// 宣言順がメンバ初期化順(judge_はdata_とbehavior_の後、実行部品はjudge_の後)。
	EnemyAIData data_;
	EnemySoundData sound_;
	std::unique_ptr<IEnemyBehavior> behavior_;
	EnemyJudge judge_;
	EnemyReactionQueue reactionQueue_;
	EnemyTelegraphEffect telegraph_;

	// 行動ステート(None/Attack/Reaction)。チケットの結果は、ステートを離れる時(Exit)に確定する。
	StateMachine<EnemyAIController, IEnemyState> stateMachine_;
	EnemyStateNone stateNone_;
	EnemyStateAttack stateAttack_;
	EnemyStateReaction stateReaction_;
	ActionResult leaveResult_ = ActionResult::Interrupted;
	bool traceLeave_ = true;

	TransformComponent* transform_ = nullptr;
	MovementComponent* movementComponent_ = nullptr;
	ModelAnimatorComponent* modelAnimatorComponent_ = nullptr;
	PostureComponent* postureComponent_ = nullptr;
	HealthComponent* healthComponent_ = nullptr;
	LifeComponent* lifeComponent_ = nullptr;
	FacingDirectionComponent* facingDirectionComponent_ = nullptr;
	WeaponSetComponent* weaponSet_ = nullptr;

	// weaponSet_取得前のSetWeapon()分の一時バッファ。Awake()で登録して空にする。
	std::vector<std::pair<std::string, Handle<WeaponComponent>>> pendingWeapons_;
	std::vector<Handle<GameObject>> ownedObjects_;
	// 風を再生中のスロット(死亡時の停止用)
	std::vector<std::string> windSlots_;

	Math::Vector3 desiredVelocity_{};
	std::string currentAnimationName_;

	bool attackAllowed_ = true;	// AttackPermissionChangedで切り替わる
	bool isVulnerable_ = false;	// Recovery中。IsHyperArmor()が参照する
	bool isInterruptible_ = false;	// 中断可能な溜め中。canInterruptの攻撃で攻撃を中断する
	bool isAttackCommitted_ = false;	// Windup/Active中。通常被弾の怯み要求を捨てる

	float frameDeltaTime_ = 0.0f;	// 要求の開始Tickを進めるために、今フレームのdtを持つ
	uint32_t nextTicketId_ = 1;

	// 乱数(判断層へはIJudgeSensors経由で渡す)。
	mutable std::mt19937 rng_;
	static inline std::optional<uint32_t> s_debugSeed_;
	static inline uint32_t s_spawnCounter_ = 0;

	// Blackboardに載せられない内部キャッシュ。
	TransformComponent* targetTransform_ = nullptr;

	CombatState state_ = CombatState::Normal;
	float brokenTimer_ = 0.0f;
	float brokenTurnTimer_ = 0.0f;	// 崩れに入った直後の正対の残り時間
	float fatalityTimer_ = 0.0f;

	bool isDead_ = false;
	float despawnTimer_ = 0.0f;

	ScopedSubscriber parrySucceededSubscriber_;
	ScopedSubscriber attackHitSubscriber_;
	ScopedSubscriber diedSubscriber_;
	ScopedSubscriber enemyKillSubscriber_;
	ScopedSubscriber downSubscriber_;
	ScopedSubscriber resurrectSubscriber_;
	ScopedSubscriber attackPermissionSubscriber_;
};
