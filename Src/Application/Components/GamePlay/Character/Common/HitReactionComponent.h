#pragma once
#include <optional>
#include "PostureComponent.h"
#include "HealthComponent.h"
#include "WeaponComponent.h"
#include "ShapeSurfaceQuery.h"
#include "HitResolution.h"
#include "Application/Definitions/Character/Common/CombatData.h"
#include "Application/Core/EventBus/Events/CombatEvents.h"

#include "Framework/Utility/KdUtility.h"

class IHitReactionQuery;

// パリィ時だけ、攻撃側データのカメラシェイク/ヒットストップ/歪みを上書きする共通演出。
struct ParryFeedbackConfig
{
	bool  enableCameraShake = true;
	float cameraShakeIntensity = 0.6f;
	bool  enableHitStop = true;
	float hitStopDurationSeconds = 0.08f;
	bool  enableDistortion = true;
};

// カメラシェイクの性格。CameraShakeSettingイベントへそのまま渡す。
struct CameraShakeProfile
{
	float perSecond = 1.5f;
	float frequency = 12.0f;
	Math::Vector3 posAmplitude = { 0.05f, 0.05f, 0.0f };
	Math::Vector3 rotAmplitude = { 0.1f, 0.1f, 0.15f };
};

struct HitFeedbackConfig
{
	ParryFeedbackConfig parry;
	CameraShakeProfile hitShake;
	CameraShakeProfile parryShake{ 6.0f, 25.0f, { 0.04f, 0.04f, 0.0f }, { 0.06f, 0.06f, 0.08f } };
};

// 被弾の裁定・ダメージ適用・演出を行う。
// 内部は「裁定+適用」と「演出」に分かれ、HitResolvedだけで繋がる。
// 演出側は将来HitFeedbackComponentへ切り出す前提で、裁定側のメンバ(Health/Posture/Query)に触れない。
class HitReactionComponent : public ComponentBase
{
public:
	explicit HitReactionComponent(GameObject* owner) : ComponentBase(owner) {}

	void Awake() override;

	// パリィ/ガード/通常被弾のどれで判定するかを問い合わせる相手を登録する
	void SetQuerySource(IHitReactionQuery* query) { query_ = query; }

	// ブロック/パリィ時のエフェクト発生元として使う自分の武器(演出用)
	void SetWeapon(Handle<WeaponComponent> weapon) { weapon_ = weapon; }

	// 被弾/パリィの演出設定(Prefabのparamsから渡す)
	void SetFeedbackConfig(const HitFeedbackConfig& config) { feedbackConfig_ = config; }

private:
	// ===== 裁定+適用 =====

	// 攻撃側(WeaponComponent)から再通知されるヒット情報の受け口
	void OnHit(const Events::AttackHit& ctx);

	// 攻撃を弾かれた時(自分が攻撃側)の受け口。体幹が満タンなら崩しとして通知する
	void OnDeflected(const Events::AttackDeflected& e);

	// 受付判定(Query未設定/死亡済み/多段ヒットの重複を弾く)。通れば被弾済みとして記録する。
	bool Accept(const Events::AttackHit& ctx);

	// 自分のHealth/Postureへ適用する。体幹崩壊は暫定でReset。
	ApplyResult Apply(const HitOutcome& outcome);

	// 体幹が満タンかを返す(被弾/弾かれの両経路で共用)。崩しを自前で扱わない相手はここでResetする。
	bool ResolvePostureBreak();

	// パリィ時の攻撃側への体幹ダメージとAttackDeflected通知
	void NotifyAttacker(const HitOutcome& outcome, const HitResolved& resolved);

	// 結果をQuery(State側)へ通知する。致死ならガード/スタガーへ入らない。
	void Dispatch(const HitOutcome& outcome, const ApplyResult& result);

	// ctxを値の通知データへ詰め替える。ctxを読むのはここだけ。
	HitResolved BuildResolved(const HitOutcome& outcome, const ApplyResult& result, const Events::AttackHit& ctx) const;

	Math::Vector3 ComputeIncomingDirection(const Events::AttackHit& ctx) const;
	Math::Vector3 ComputeDirectionFromAttacker(GameObject* attacker) const;

	IHitReactionQuery* query_ = nullptr;
	PostureComponent* postureComponent_ = nullptr;
	HealthComponent* healthComponent_ = nullptr;
	TransformComponent* transform_ = nullptr;

	ScopedSubscriber subscriber_;
	ScopedSubscriber deflectedSubscriber_;

	// ===== 演出(HitResolvedだけを入力にする) =====

	// SE/カメラシェイク/ヒットストップ/エフェクト/歪みの入口
	void PlayFeedback(const HitResolved& r);

	const ReactionEventConfig& SelectReaction(const HitResolved& r) const;

	// 反射エフェクト: 自武器上の最近点から、法線+反射の合成方向へ出す
	void SpawnReflectEffect(const ReactionEventConfig& config, const HitResolved& r);
	// 通常エフェクト: 衝突点から、攻撃側へ向けた法線方向へ出す
	void SpawnNormalEffect(const ReactionEventConfig& config, const HitResolved& r);

	static Math::Vector3 ComputeBodyHitNormal(const HitResolved& r);
	static Math::Vector3 BlendReflectDirection(const Math::Vector3& normal, const Math::Vector3& incoming, float normalBlendRatio);

	// 自武器と攻撃側武器の最近点対。取れなければnullopt。
	std::optional<ShapeSurfaceQuery::ClosestPair> FindWeaponClashPoints(const HitResolved& r) const;

	Handle<WeaponComponent> weapon_;
	HitFeedbackConfig feedbackConfig_;
};
