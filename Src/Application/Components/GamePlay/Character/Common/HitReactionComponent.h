#pragma once
#include <optional>
#include "PostureComponent.h"
#include "HealthComponent.h"
#include "WeaponComponent.h"
#include "ShapeSurfaceQuery.h"
#include "HitResolution.h"
#include "HitFeedbackConfig.h"
#include "Application/Definitions/Character/Common/CombatData.h"
#include "Application/Core/EventBus/Events/CombatEvents.h"

#include "Framework/Utility/KdUtility.h"

class IHitReactionQuery;

// 被弾の裁定とダメージ適用を行い、結果をEvents::HitOccurredで通知する。
// 演出は同じ持ち主のCombatFeedbackComponentが購読して生成するため、ここでは出さない。
class HitReactionComponent : public ComponentBase
{
public:
	explicit HitReactionComponent(GameObject* owner) : ComponentBase(owner) {}

	void Awake() override;

	// パリィ/ガード/通常被弾のどれで判定するかを問い合わせる相手を登録する
	void SetQuerySource(IHitReactionQuery* query) { query_ = query; }

	// ブロック/パリィ時のエフェクト発生元として使う自分の武器(演出用)
	void SetWeapon(Handle<WeaponComponent> weapon) { weapon_ = weapon; }

	// 旧Prefabのparams互換。演出は被弾側のFeedbackコンポーネントへ移ったため使われない
	void SetFeedbackConfig(const HitFeedbackConfig&) {}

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

	// ===== 演出用の幾何(演出システムへ渡す事実だけを詰める) =====

	// bodyNormal/clashPos/clashNormalを埋める。取れない場合のフォールバックもここで済ませる。
	void FillFeedbackGeometry(HitResolved& r) const;

	static Math::Vector3 ComputeBodyHitNormal(const HitResolved& r);

	// 自武器と攻撃側武器の最近点対。取れなければnullopt。
	std::optional<ShapeSurfaceQuery::ClosestPair> FindWeaponClashPoints(const HitResolved& r) const;

	Handle<WeaponComponent> weapon_;
	bool warnedNoFeedback_ = false;	// CombatFeedbackComponent不在の警告を1回だけ出す
};
