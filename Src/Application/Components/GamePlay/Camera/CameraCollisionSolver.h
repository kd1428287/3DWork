#pragma once
#include "CameraTypes.h"

// 壁めり込み防止の設定。既定値は、旧CameraFactoryが設定していた値。
struct CameraCollisionParams
{
	float sweepRadius = 0.3f;                          // カメラの太さの近似半径
	float skinWidth = 0.3f;                            // 壁面からどれだけ手前で止めるか
	float pullOutSpeed = 8.0f;                         // 障害物が無くなった後、理想位置へ戻る速度(m/s)
	Math::Vector3 pivotOffset{ 0.0f, 0.0f, 0.0f };     // ピボットを対象の注視点からずらす量
};

// ============================================================
// カメラの貫通防止。コンポーネントではなく、CameraComponentが所有する部品。
// Transformには触らず、受け取ったCameraPoseの位置だけを補正する。
//
// 旧CameraCollisionComponentからの変更点:
//   ・追従対象のHandleを別に持たない。ピボットと自己ヒット除外対象は、
//     CameraComponentが解決済みの対象から渡す(対象の二重管理をやめた)。
//
// --- 既知の制約(旧から変更なし) ---------------------------------
//   - ピボット自体が地形の内部にめり込んでいる場合、レイが「当たらない」と
//     誤判定され、カメラが壁を素通りする(fail-open)。未解決。
//   - 除外できる自己ヒット対象は1体のみ(追従対象の持ち主)。
//   - sweepRadiusはSphere/Capsule/Boxにしか効かず、地形(Mesh/Polygon)には効かない。
//     地形の角のすり抜けは防げていない。未解決。
//   - イベントカメラ(CameraDirector)の出力はこの補正の対象外。
// ============================================================
class CameraCollisionSolver {
public:
	void SetParams(const CameraCollisionParams& params) { params_ = params; }

	// 対象が切り替わった/初めて決まったときに、到達比率を1へ戻す
	void Reset() { ratio_ = 1.0f; }

	// pose.position(Followが決めた理想位置)を、壁に当たらない位置へ補正する。
	//   pivotBase  : 追従対象の注視点(ワールド)。params_.pivotOffsetが加算される
	//   ignoreOwner: 自己ヒットを除外するGameObject(追従対象の持ち主)
	void Apply(CameraPose& pose, const Math::Vector3& pivotBase, GameObject* ignoreOwner,
		const ColliderRegistry* registry, float deltaTime) {
		if (registry == nullptr) return; // 1フレーム目は判定をスキップ

		const Math::Vector3 pivot = pivotBase + params_.pivotOffset;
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
			*registry, pivot, dir, desiredDistance, params_.sweepRadius,
			ColliderCategory::Ground | ColliderCategory::CameraBump,
			hit, ignoreOwner);

		if (blocked) {
			targetRatio = std::clamp((hit.result.distance - params_.skinWidth) / desiredDistance, 0.0f, 1.0f);
		}

		// 近づく方向は瞬時に反映(めり込みを確実に防ぐ)。
		// 離れる方向(障害物解消後に理想位置へ戻す)だけ緩やかに補間する。
		if (targetRatio < ratio_) {
			ratio_ = targetRatio;
		}
		else {
			ratio_ = std::min(targetRatio, ratio_ + (params_.pullOutSpeed / desiredDistance) * deltaTime);
		}

		if (ratio_ < 1.0f) {
			pose.position = pivot + dir * (desiredDistance * ratio_);
		}
	}

private:
	CameraCollisionParams params_;
	float ratio_ = 1.0f; // 理想距離に対する現在の到達比率(1=障害物なし)
};
