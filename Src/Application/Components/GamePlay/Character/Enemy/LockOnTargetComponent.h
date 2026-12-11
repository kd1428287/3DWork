#pragma once
#include "../../../Core/BoneSocketComponent.h"
#include "../../Camera/LockOnAim.h"
#include "Application/Core/EventBus/Events/CombatEvents.h"
#include "../Common/HealthComponent.h"

// ============================================================
// 「ロックオン可能な対象である」ことを示すマーカー兼データコンポーネント。
// PlayerLockOnComponentはEnemyStatusControllerを直接知らず、
// このコンポーネントの有無とIsLockable()だけを見て判定する。
// 敵以外(破壊オブジェクト等)へロックオンを拡張したい場合も、
// このコンポーネントを付けるだけで対応できるようにする狙い。
//
// カメラ(CameraFollowComponent)へは、ILockOnAimSource経由で
// 「どこを見るか(注視点)」と「どれくらいの大きさか(framingRadius)」を提供する。
// 選定(PlayerLockOnComponent)・範囲外解除・カメラ注視は、すべて
// GetReticlePosition()という同じ座標を参照する。
// ============================================================
class LockOnTargetComponent : public ComponentBase, public ILockOnAimSource
{
public:
	explicit LockOnTargetComponent(GameObject* owner) : ComponentBase(owner) {}

	void Awake() override {
		transform_ = GetOwner()->GetComponent<TransformComponent>();

		// ロック照準を合わせたい高さがあるならBoneSocketComponentを併用する
		reticleSocket_ = GetOwner()->GetComponent<BoneSocketComponent>();

		// 死亡時に自動で解除対象にする。
		// HealthComponentの有無(=コンポーネントの生成順)に依存しないよう、
		// 常に購読しておく(HealthComponentが無ければイベントが来ないだけ)。
		subscriber_ = GetOwner()->GetLocalEventBus().SubscribeScoped<Events::Died>(
			[this](const Events::Died& /*e*/) { isLockable_ = false; });
	}

	bool IsLockable() const { return isLockable_; }

	// リスポーン/プール再利用時に呼ぶ。死亡でfalseになった状態を戻せる。
	void SetLockable(bool lockable) { isLockable_ = lockable; }

	// BoneSocketComponentを使わない場合の、ルート位置からの注視点オフセット
	void SetOffset(const Math::Vector3& offset) { offset_ = offset; }

	// カメラの画角に収めたい大きさの目安(メートル、半径)。
	// 標準サイズの敵は0のままでよい。大きい敵(ボス等)だけ設定すると、
	// ロック中にカメラが引く(CameraFollowComponent::SetBossPullback参照)。
	void SetFramingRadius(float radius) { framingRadius_ = radius; }
	float GetFramingRadius() const { return framingRadius_; }

	// ロック時にカメラ/UIが狙う実座標(ワールド)
	Math::Vector3 GetReticlePosition() const {
		// BoneSocketComponentのGetPosition()は「ボーンからのローカルオフセット」であり
		// ワールド位置ではない。ワールド位置はワールド行列の平行移動成分から取る。
		if (reticleSocket_ != nullptr) return reticleSocket_->GetWorldMatrix().Translation();
		return transform_ ? transform_->GetPosition() + offset_ : Math::Vector3::Zero;
	}

	// ILockOnAimSource
	bool TryGetAim(LockOnAim& out) const override {
		out.point = GetReticlePosition();
		out.framingRadius = framingRadius_;
		return true;
	}

private:
	bool isLockable_ = true;
	Math::Vector3 offset_ = { 0,1.5,0 };
	float framingRadius_ = 0.0f;
	TransformComponent* transform_ = nullptr;
	BoneSocketComponent* reticleSocket_ = nullptr;
	ScopedSubscriber subscriber_;
};
