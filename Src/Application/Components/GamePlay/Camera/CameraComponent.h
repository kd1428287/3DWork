#pragma once
#include "ICameraView.h"
#include "CameraTypes.h"
#include "CameraFollowComponent.h"
#include "CameraCollisionComponent.h"
#include "CameraShakeComponent.h"
#include "CameraOrbitComponent.h"
#include "CameraZoomComponent.h"
#include "CameraDirectorComponent.h"

// カメラを表すコンポーネント
// 責務は以下の4つ:
//   1. 「これがカメラである」ことの管理(SceneContext::activeCameraへの登録)
//   2. 外部へのカメラ情報の提供(ICameraView: 位置/視線方向/移動基準yaw)
//   3. 同一GameObject上のカメラ関連コンポーネントの実行順序の保証
//   4. 最終姿勢のTransform/KdCameraへの書き込み(1フレームに1回だけ)
//
// PostUpdateのパイプライン:
//   Follow(姿勢生成) → Collision(壁補正) → Director(イベントカメラ上書き、任意)
//     → Shake(最終姿勢にだけ載せる) → Transformへ書き込み
//   各段は「姿勢を受けて姿勢を返す」だけで、Transformを途中で読み書きしない。
//
// 時間の扱い:
//   カメラはunscaledの時間で動かす(スローモーション中に追従が重くならない)。
//   ただしdeltaTimeが0(ポーズ/ヒットストップ等)のときはカメラも止める。
//   シェイクだけは常にunscaled(ヒットストップ中も揺れる)。
class CameraComponent : public ComponentBase, public ICameraView {
public:
	explicit CameraComponent(GameObject* owner) : ComponentBase(owner)
	{
		camera_ = std::make_unique<KdCamera>();
		camera_->SetProjectionMatrix(appliedFov_);
	}

	void Awake() override
	{
		transform_ = GetOwner()->GetComponent<TransformComponent>();

		follow_ = GetOwner()->GetComponent<CameraFollowComponent>();
		collision_ = GetOwner()->GetComponent<CameraCollisionComponent>();
		shake_ = GetOwner()->GetComponent<CameraShakeComponent>();
		director_ = GetOwner()->GetComponent<CameraDirectorComponent>(); // 任意

		if (auto* ctx = GetOwner()->GetContext()) {
			ctx->objectManager->SetActiveCamera(this);
		}
	}

	void OnDestroy() override {
		if (auto* ctx = GetOwner()->GetContext()) {
			if (ctx->activeCamera == this) {
				ctx->objectManager->SetActiveCamera(nullptr);
			}
		}
	}

	void PostUpdate(float deltaTime) override
	{
		if (transform_ == nullptr) return;

		const SceneContext* ctx = GetOwner()->GetContext();
		const float unscaledDt = ctx ? ctx->unscaledDeltaTime : deltaTime;
		const float cameraDt = (deltaTime > 0.0f) ? unscaledDt : 0.0f;

		// 1. 通常カメラの姿勢(Follow → Collision)
		CameraPose pose;
		if (follow_ != nullptr && follow_->Resolve(cameraDt, pose)) {
			if (collision_ != nullptr) collision_->Apply(pose, cameraDt);
		}
		else {
			// 追従対象が無い: 前フレームの(シェイク前の)姿勢を保つ。
			// ただし外部がTransformを直接動かした場合は、その値を採用する。
			pose = (rigPoseValid_ && !IsTransformModifiedExternally()) ? rigPose_ : PoseFromTransform();
		}
		rigPose_ = pose;
		rigPoseValid_ = true;
		UpdateMovementYaw();

		// 2. イベントカメラ等による上書き(リクエストが無ければ素通し)
		float shakeWeight = 1.0f;
		if (director_ != nullptr) {
			const CameraContext cameraContext{ rigPose_, cameraDt, unscaledDt, deltaTime, ctx };
			director_->Resolve(pose, cameraContext);
			shakeWeight = director_->GetShakeWeight();

			CameraPose adoptPose;
			if (director_->TryConsumeAdoptPose(adoptPose) && follow_ != nullptr) {
				follow_->AdoptAim(adoptPose);
			}
		}
		viewPose_ = pose; // シェイク前

		// 3. シェイク(最終姿勢にだけ載せる。viewPose_/rigPose_には載せない)
		if (shake_ != nullptr) shake_->Apply(pose, unscaledDt, shakeWeight);

		// 4. 書き込み(1フレームに1回)
		ApplyToTransform(pose);
	}

	// ---------------------------------------------------------------
	// ICameraView
	// ---------------------------------------------------------------

	Math::Vector3 GetViewPosition() const override { return viewPose_.position; }

	Math::Vector3 GetViewDirection() const override {
		Math::Vector3 direction = ViewDirectionFromRotation(viewPose_.rotation);
		direction.Normalize();
		return direction;
	}

	float GetMovementYaw() const override { return movementYaw_; }

	// ---------------------------------------------------------------
	// 既存API
	// ---------------------------------------------------------------

	// シェイク込みの現在位置(Transformの値)。
	// ロック選定など「見え方の基準」には使わず、GetViewPosition()を使うこと。
	Math::Vector3 GetPosition() const { return transform_ ? transform_->GetPosition() : Math::Vector3{}; }

	// 【互換用・新規コードでは使わないこと】
	// TransformComponent::GetForward()の値をそのまま返す。これは「カメラが向いている方向」
	// ではなく「アンカー→カメラのアーム方向(=視線の逆)」である。
	// 実際の視線方向はGetViewDirection()を使う。
	Math::Vector3 GetForward() const { return transform_ ? transform_->GetForward() : Math::Vector3{}; }

	// プレイヤーの移動入力(ローカル軸)をワールド空間へ変換するための、
	// カメラ基準のyaw回転を返す。シェイク・イベントカメラの影響を受けない。
	Math::Quaternion GetMovementYawRotation() const {
		return Math::Quaternion::CreateFromAxisAngle(Math::Vector3::Up, movementYaw_);
	}

	// イベントカメラ等によって通常カメラが上書きされ得る状態か
	bool IsOverridden() const { return director_ != nullptr && director_->IsOverridden(); }

	KdCamera& GetCamera() { return *camera_; }

private:
	CameraPose PoseFromTransform() const {
		CameraPose pose;
		pose.position = transform_->GetPosition();
		pose.rotation = transform_->GetRotation();
		pose.fov = appliedFov_;
		return pose;
	}

	// 自分が最後に書き込んだ後で、他者がTransformを変更したか
	bool IsTransformModifiedExternally() const {
		return transform_->GetLocalVersion() != writtenVersion_;
	}

	void ApplyToTransform(const CameraPose& pose) {
		transform_->SetPosition(pose.position);
		transform_->SetRotation(pose.rotation);
		writtenVersion_ = transform_->GetLocalVersion();

		if (std::abs(pose.fov - appliedFov_) > kFovEpsilon) {
			appliedFov_ = pose.fov;
			camera_->SetProjectionMatrix(appliedFov_);
		}
	}

	// 通常カメラ(シェイク前)の視線の水平成分からyawを更新する。
	// ほぼ真上/真下を向いて水平成分が取れないときは、直前の値を保つ。
	void UpdateMovementYaw() {
		Math::Vector3 view = ViewDirectionFromRotation(rigPose_.rotation);
		view.y = 0.0f;
		if (view.LengthSquared() > kMinForwardLengthSq) {
			movementYaw_ = std::atan2(view.x, view.z);
		}
	}

	TransformComponent* transform_ = nullptr;
	CameraFollowComponent* follow_ = nullptr;
	CameraCollisionComponent* collision_ = nullptr;
	CameraShakeComponent* shake_ = nullptr;
	CameraDirectorComponent* director_ = nullptr; // 同一GameObjectの兄弟、任意
	std::unique_ptr<KdCamera> camera_ = nullptr;

	CameraPose rigPose_;            // 通常カメラの姿勢(Follow+Collision後、Director/Shake前)
	bool rigPoseValid_ = false;
	CameraPose viewPose_;           // 実際に見える姿勢(Director後、Shake前)
	float movementYaw_ = 0.0f;

	uint32_t writtenVersion_ = 0;   // 自分が最後に書き込んだ時点のTransformのバージョン
	float appliedFov_ = 60.0f;      // KdCameraへ反映済みのFOV(度)

	static constexpr float kMinForwardLengthSq = 1e-6f;
	static constexpr float kFovEpsilon = 0.01f;
};
