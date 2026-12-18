#pragma once
#include <string>
#include <vector>
#include "Application/Definitions/Character/Common/CombatState.h"
#include "Application/Components/GamePlay/Character/Judge/ActionContract.h"
#include "EnemySoundData.h"

class GameObject;
class TransformComponent;
class MovementComponent;
class ModelAnimatorComponent;
class FacingDirectionComponent;
class WeaponSetComponent;
class PostureComponent;
class HealthComponent;
class LifeComponent;
class EnemyTelegraphEffect;
class EnemyReactionQueue;
struct EnemyCombatBehaviorDefinition;
struct MotionClipData;
struct AttackData;
struct AttackSpawnData;

// ステートからの遷移要求の受け口(コントローラが実装する)。
class IEnemyStateRequester
{
public:
	virtual ~IEnemyStateRequester() = default;

	// 自然終了してNoneへ戻る(チケットはCompleted)。
	virtual void ChangeStateToNone() = 0;
	// ステートのExit()が参照する。離れた理由に応じたチケット結果と、結果ログを出すか。
	virtual ActionResult LeaveResult() const = 0;
	virtual bool ShouldTraceLeave() const = 0;

	// 崩れの時間切れ。HP0なら少し戻し、体幹を戻してNoneへ復帰する。
	virtual void RecoverFromBroken() = 0;
	// 死亡後の猶予が尽きた。所有物ごと破棄する。
	virtual void RequestDespawn() = 0;
	// 死亡後の猶予が尽きた時に呼ぶ。消滅演出(ディゾルブ)を始めたらtrue。
	// 演出を持たない敵はfalseを返す(呼び出し側はすぐRequestDespawnする)。
	virtual bool BeginDespawnDissolve() = 0;
	// BeginDespawnDissolveで始めた消滅演出が終わったか。
	virtual bool IsDespawnDissolveFinished() const = 0;
};

// Stateが依存するコンポーネント束と共有状態。PlayerStateContextと対になる。
// ポインタはコントローラのAwakeで設定する。
struct EnemyStateContext
{
	GameObject* owner = nullptr;
	TransformComponent* transform = nullptr;
	MovementComponent* movement = nullptr;
	ModelAnimatorComponent* animator = nullptr;
	FacingDirectionComponent* facing = nullptr;
	WeaponSetComponent* weaponSet = nullptr;
	PostureComponent* posture = nullptr;
	HealthComponent* health = nullptr;
	LifeComponent* life = nullptr;
	EnemyTelegraphEffect* telegraph = nullptr;
	EnemyReactionQueue* reactionQueue = nullptr;
	IEnemyStateRequester* requester = nullptr;
	const EnemyCombatBehaviorDefinition* combat = nullptr;
	const EnemySoundData* sound = nullptr;
	const void* traceKey = nullptr;	// EnemyTraceのキー(コントローラのポインタ)

	// ターゲット。コントローラが毎フレーム更新する。
	TransformComponent* targetTransform = nullptr;
	bool hasTarget = false;

	// 移動の出力(IMovementSourceがこれを返す)とアニメの重複判定用。
	Math::Vector3 desiredVelocity = Math::Vector3::Zero;
	std::string currentAnimationName;
	std::vector<std::string> windSlots;	// 風を再生中のスロット(中断時の停止用)

	// 攻撃ステートが書き換える共有フラグ。被弾の裁定が読む。
	bool isVulnerable = false;		// Recovery中、または崩れ中
	bool isAttackCommitted = false;	// Windup/Active中
	bool isInterruptible = false;	// 中断可能な溜め中

	Math::Vector3 GetPosition() const;
	Math::Vector3 GetTargetPositionOrSelf() const;

	// --- 移動 ---
	// velocityには正規化済みの方向のみ渡す。大きさはSetMovementSpeed()で設定する。
	void SetDesiredVelocity(const Math::Vector3& velocity);
	void StopMovement();
	void SetMovementSpeed(float speed);

	// --- 向き ---
	void FaceHorizontalTarget(const Math::Vector3& targetPosition);
	// 毎フレーム呼んで目標方向を更新する。FacingDirectionComponentが無ければ瞬時に正対する。
	void FaceTargetSmoothly(const Math::Vector3& targetPosition, float turnSpeed);
	void StopFacingTarget();

	// --- アニメーション ---
	void PlayAnimation(const MotionClipData& clip);

	// --- 武器 ---
	void SetWeaponHitBoxEnabled(const std::vector<std::string>& slots, bool enabled);
	void SetWeaponTrailEmitting(const std::vector<std::string>& slots, bool emitting);
	// 開始はpresetが空なら何もしない。
	void SetWeaponWindEmitting(const std::vector<std::string>& slots, bool emitting, const std::string& preset = "");
	void StopWeaponWind();
	void ApplyAttackData(const AttackData& attack);
	void SpawnAttackObject(const AttackSpawnData& spawn, const AttackData& attack);

	// --- 共有フラグ(変化時にトレースを出す) ---
	void SetVulnerable(bool vulnerable);
	void SetAttackCommitted(bool committed);
	void SetInterruptible(bool interruptible);

	// --- 効果音 ---
	void PlaySE(const std::string& id) const;
	void PlayAttackSwingSE() const;
};
