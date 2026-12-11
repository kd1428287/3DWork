#pragma once
#include "CameraTargetComponent.h"
#include "CameraTypes.h"

// カメラの貫通防止を責務とする。
// CameraComponent::PostUpdate()から、Follow(姿勢生成)の直後に呼ばれる。
// Transformには触らず、受け取ったCameraPoseの位置だけを補正する。

// --- 既知の制約 ---------------------------------------------------
//   - ピボット自体が地形の内部にめり込んでいる場合、レイが
//     「当たらない」と誤判定され、逆にカメラが壁を素通りする
//     (fail-openする)。未解決。
//   - 除外できる自己ヒット対象はpivotTargetの持ち主1体のみ。
//     プレイヤーに追従する別GameObjectの装備等は除外されない
//     (ただし判定カテゴリがGround|CameraBumpに限られるため実害は小さい)。
//   - sweepRadius_はSphere/Capsule/Boxにしか効かず、地形(Mesh/Polygon)
//     には効かない(RaycastSystem::SphereCastClosestのコメント参照)。
//     つまり地形カテゴリに対しては実質半径0のレイキャストと同じで、
//     地形の角のすり抜けは今のところ防げていない。未解決。
//   - イベントカメラ(CameraDirectorComponent)の出力はこの補正の対象外。
//     補正が掛かるのはFollowの出力(通常カメラ)だけ。
//
class CameraCollisionComponent : public ComponentBase {
public:
	explicit CameraCollisionComponent(GameObject* owner) : ComponentBase(owner) {}

	// カメラの太さの近似半径
	void SetSweepRadius(float radius) { sweepRadius_ = radius; }

	// 別GameObjectのコンポーネントを参照するため、Handle<T>で受け取る。
	void SetPivotTarget(Handle<CameraTargetComponent> target) { pivotTarget_ = target; }

	// ピボットをターゲットの注視点から少し上に持ち上げる
	void SetPivotOffset(const Math::Vector3& offset) { pivotOffset_ = offset; }

	// 壁面からどれだけ手前で止めるか(めり込み防止の余白)。
	void SetSkinWidth(float skin) { skinWidth_ = skin; }

	// 障害物が無くなった後、desiredへ戻る速度(m/s)。
	void SetPullOutSpeed(float speed) { pullOutSpeed_ = speed; }

	// pose.position(Followが決めた理想位置)を、壁に当たらない位置へ補正する。
	void Apply(CameraPose& pose, float deltaTime) {
		CameraTargetComponent* pivotTarget = pivotTarget_.Resolve();
		if (pivotTarget == nullptr) return;

		const SceneContext* context = GetOwner()->GetContext();
		const ColliderRegistry* registry = context ? context->colliderRegistry : nullptr;
		if (registry == nullptr) return; // GroundSensorComponentと同じく、1フレーム目は判定をスキップ

		// 自己ヒット除外対象はここで導出する(独立フィールドとして別途保持しない)。
		GameObject* ignoreOwner = pivotTarget->GetOwner();

		const Math::Vector3 pivot = pivotTarget->GetFixationPoint() + pivotOffset_;
		const Math::Vector3 desired = pose.position;

		const Math::Vector3 toDesired = desired - pivot;
		const float desiredDistance = toDesired.Length();
		if (desiredDistance <= 1e-4f) return; // ピボットとほぼ同位置: 補正のしようがない

		const Math::Vector3 dir = toDesired / desiredDistance;

		// 「理想距離に対する到達比率」で状態を持つ。
		// 絶対距離で持つと、ズーム/ロックで理想距離が変わっただけで
		// 戻り速度制限に引っかかって遅れるため。
		float targetRatio = 1.0f;

		RaycastSystem::Hit hit;
		const bool blocked = RaycastSystem::SphereCastClosest(
			*registry, pivot, dir, desiredDistance, sweepRadius_,
			ColliderCategory::Ground | ColliderCategory::CameraBump,
			hit, ignoreOwner);

		if (blocked) {
			targetRatio = std::clamp((hit.result.distance - skinWidth_) / desiredDistance, 0.0f, 1.0f);
		}

		// 近づく方向は瞬時に反映(めり込みを確実に防ぐ)。
		// 離れる方向(障害物解消後にdesiredへ戻す)だけ緩やかに補間する。
		if (targetRatio < ratio_) {
			ratio_ = targetRatio;
		}
		else {
			ratio_ = std::min(targetRatio, ratio_ + (pullOutSpeed_ / desiredDistance) * deltaTime);
		}

		if (ratio_ < 1.0f) {
			pose.position = pivot + dir * (desiredDistance * ratio_);
		}
	}

private:
	Handle<CameraTargetComponent> pivotTarget_;

	Math::Vector3 pivotOffset_{ 0.0f, 1.0f, 0.0f };
	float skinWidth_ = 0.3f;
	float pullOutSpeed_ = 8.0f;
	float ratio_ = 1.0f; // 理想距離に対する現在の到達比率(1=障害物なし)
	float sweepRadius_ = 0.55f;
};
