
#pragma once
#include "../Enemy/LockOnTargetComponent.h"
#include "Application/Definitions/Character/Player/PlayerCombatTypes.h"
#include "../../Camera/CameraComponent.h"

// ============================================================
// ロックオン対象の「選定」を担当するコンポーネント。
// PlayerStatusControllerの兄弟コンポーネントとしてPlayerにアタッチする。
//
// 現在ロック中の対象そのもの(状態)はSceneContext::lockedTargetに
// 集約している(activeCameraと同じ「シーンに1つだけの既知の対象」置き場
// という既存の方針に沿う)。このコンポーネントは「誰をロックするか」を
// 決める選定ロジックと、その結果をSceneContextへ書き込む処理だけを持ち、
// 状態そのものは持たない。これにより、カメラ側(CameraFollowComponent等)や
// 将来増えるかもしれない他のシステムも、このクラスの型を知らずに
// SceneContext::lockedTargetを読むだけでロック対象を参照できる。
//
// カメラの見え方はICameraView経由でのみ参照する(CameraComponentの具象型や
// 内部のTransformには触れない)。アクティブカメラは毎回SceneContextから引くので、
// カメラとの生成順に依存しない。
//
// 距離(取得範囲・解除範囲)はプレイヤー(このコンポーネントの持ち主)から測る。
// カメラ位置から測ると、ズームやボス引きで実質の範囲が変わってしまうため。
// 画角(画面中心への近さ)だけはカメラの視線で測る。
//
// 選定ロジック(FindNearestToScreenCenter)は状態を変更しない問い合わせ
// 関数として公開しており、"lock"入力によるロック確定(TryLockOn)だけでなく、
// 未ロック時の攻撃対象決定(PlayerStatusController::FaceAttackTarget)にも
// そのまま使い回す。
//
// レイキャストではなくカメラ視線との内積でランキングする方式を
// 採用している(複数候補から「画面中心に一番近いもの」を選ぶ用途には
// 一点判定のレイより向いており、View/Projection行列も不要なため)。
//
// EnemyStatusController/HealthComponent等、敵側の内部実装は一切知らず
// LockOnTargetComponentの有無とIsLockable()だけを見て判定する。
//
// 【未対応】壁越しのロック(遮蔽判定)、距離の重み付け、ターゲット切り替え。
// ============================================================
class PlayerLockOnComponent : public ComponentBase
{
public:
	explicit PlayerLockOnComponent(GameObject* owner) : ComponentBase(owner) {}

	void Awake() override {
		transform_ = GetOwner()->GetComponent<TransformComponent>();
	}

	void Update(float /*deltaTime*/) override {
		auto* context = GetOwner()->GetContext();
		if (context == nullptr) return;

		// ロック中の対象が死亡/射程外になったら自動解除する。
		GameObject* target = context->lockedTarget.Resolve();
		if (target == nullptr) return;

		LockOnTargetComponent* targetComp = target->GetComponent<LockOnTargetComponent>();
		if (targetComp == nullptr || !targetComp->IsLockable() || !IsWithinReleaseRange(*targetComp)) {
			ClearLockOn();
		}
	}

	// "lock"入力から呼ばれる。既にロック中の場合の挙動(維持/切り替え/解除)は
	// 呼び出し側(PlayerStatusController::HandleActionInput)のポリシーに委ねる。
	void TryLockOn() {
		auto* context = GetOwner()->GetContext();
		if (context == nullptr || context->objectManager == nullptr) return;

		if (GameObject* nearest = FindNearestToScreenCenter()) {
			context->objectManager->SetLockedTarget(Handle<GameObject>(nearest));
		}
	}

	void ClearLockOn() {
		auto* context = GetOwner()->GetContext();
		if (context != nullptr && context->objectManager != nullptr) {
			context->objectManager->SetLockedTarget(Handle<GameObject>());
		}
	}
	bool IsLockedOn() const {
		return GetOwner()->GetContext() != nullptr && GetOwner()->GetContext()->lockedTarget.Resolve() != nullptr;
	}
	GameObject* GetLockedTarget() const {
		return GetOwner()->GetContext() != nullptr ? GetOwner()->GetContext()->lockedTarget.Resolve() : nullptr;
	}

	// 画面中心に最も近いロック可能対象を検索するだけの関数(状態は変更しない)。
	GameObject* FindNearestToScreenCenter() const {
		const ICameraView* view = GetView();
		auto* context = GetOwner()->GetContext();
		if (view == nullptr || context == nullptr || context->objectManager == nullptr) return nullptr;

		const Math::Vector3 camPos = view->GetViewPosition();
		const Math::Vector3 camForward = view->GetViewDirection(); // 実際の視線方向(正規化済み)
		const Math::Vector3 origin = GetRangeOrigin(camPos);       // 距離の基準(プレイヤー)

		GameObject* best = nullptr;
		float bestDot = kLockOnHalfFovCos; // これより中心寄りのものだけ候補にする

		// ObjectManager::FindComponents<T>()が既にシーン走査を提供しているため、
		// 独自のレジストリ登録は持たない。
		for (LockOnTargetComponent* target : context->objectManager->FindComponents<LockOnTargetComponent>()) {
			if (!target->IsLockable()) continue;

			const Math::Vector3 reticle = target->GetReticlePosition();
			if ((reticle - origin).LengthSquared() > kLockOnRange * kLockOnRange) continue;

			Math::Vector3 toTarget = reticle - camPos;
			if (toTarget.LengthSquared() <= kDirectionEpsilon) continue;

			toTarget.Normalize();
			const float dot = camForward.Dot(toTarget);
			if (dot > bestDot) {
				bestDot = dot;
				best = target->GetOwner();
			}
		}
		return best;
	}

private:
	// アクティブカメラの見え方。毎回SceneContextから引く(生成順に依存しない)。
	const ICameraView* GetView() const {
		auto* context = GetOwner()->GetContext();
		return context != nullptr ? context->activeCamera : nullptr;
	}

	// 距離の基準位置。プレイヤーのTransformが無いときだけ、渡されたフォールバック(カメラ位置)を使う。
	Math::Vector3 GetRangeOrigin(const Math::Vector3& fallback) const {
		return transform_ != nullptr ? transform_->GetPosition() : fallback;
	}

	// 解除判定。選定と同じレティクル座標で測り、取得距離より少し広い範囲を
	// 許容する(境界付近で「ロック→即解除」を繰り返さないためのヒステリシス)。
	bool IsWithinReleaseRange(const LockOnTargetComponent& target) const {
		const ICameraView* view = GetView();
		if (transform_ == nullptr && view == nullptr) return true; // 基準が無い間は、距離を測れないので維持する

		const Math::Vector3 origin = GetRangeOrigin(view != nullptr ? view->GetViewPosition() : Math::Vector3::Zero);
		const float releaseRange = kLockOnRange * kLockOnReleaseRangeScale;
		const float distSq = (target.GetReticlePosition() - origin).LengthSquared();
		return distSq <= releaseRange * releaseRange;
	}

	// ロック状態そのものはここでは保持しない。SceneContext::lockedTarget
	// (activeCameraと同じ「シーンに1つだけの既知の対象」置き場)を唯一の
	// 保持場所とし、このコンポーネントは選定ロジックとその書き込みだけを
	// 担当する。

	TransformComponent* transform_ = nullptr;

	// ロックオンの距離と画角
	static constexpr float kLockOnRange = 150.0f;
	static constexpr float kLockOnReleaseRangeScale = 1.2f; // 解除は取得距離の1.2倍まで許容
	static constexpr float kLockOnHalfFovCos = 0.5f; // 目安: 前方±60度くらいを候補とする
};
