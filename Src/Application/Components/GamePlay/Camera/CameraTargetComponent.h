#pragma once
#include "Application/Definitions/Character/Common/CharacterCollisionDefaults.h"
#include "Application/Core/EventBus/Events/CameraEvents.h"

// 初期設定(Prefab/JSONから渡す値)。既定値は目線の高さ(体格の共通定数)。
struct CameraTargetConfig
{
	Math::Vector3 offset = { 0.0f, CharacterCollisionDefaults::kEyeHeight, 0.0f };

	// 高いほど優先される。複数の候補があるとき、カメラはこの値が最大のものを追う。
	float priority = 0.0f;

	// どのカメラが追うか。CameraRigConfig::cameraIdと一致するカメラだけが、これを候補にする。
	int cameraId = 0;
};

// 持ち主がカメラへ渡す、今フレームの視点入力(生の入力量)。
struct CameraTargetInput
{
	Math::Vector2 lookDelta = Math::Vector2::Zero; // 視点移動量(感度はカメラ側で掛ける)
	float zoomDelta = 0.0f;                        // ズーム量(正で寄る)
};

// カメラの追従対象になれるようにするコンポーネント。
// 生成時と優先度/cameraId変更時に、シーンバスへCameraTargetChangedを発行する。
// 対象の決定はカメラ側(CameraComponent)が行う。
class CameraTargetComponent : public ComponentBase, public ICameraTarget {
public:
	using Config = CameraTargetConfig;

	explicit CameraTargetComponent(GameObject* owner) : ComponentBase(owner) {}

	void SetConfig(const Config& config) {
		offset_ = config.offset;
		priority_ = config.priority;
		cameraId_ = config.cameraId;
		NotifyChanged();
	}

	void Awake() override {
		transform_ = GetOwner()->GetComponent<TransformComponent>();
		NotifyChanged();
	}

	Math::Vector3 GetFixationPoint() const override {
		return transform_ ? (transform_->GetPosition() + offset_) : Math::Vector3::Zero;
	}

	Math::Quaternion GetTargetRotation() const override {
		return transform_ ? transform_->GetRotation() : Math::Quaternion::Identity;
	}

	void SetOffset(const Math::Vector3& offset) { offset_ = offset; }

	// 持ち主が毎フレーム書き込む(上書き。溜めない)。
	void SetCameraInput(const Math::Vector2& lookDelta, float zoomDelta = 0.0f) { input_ = CameraTargetInput{ lookDelta, zoomDelta }; }

	// カメラが取り出す。取り出すと空に戻る(持ち主が書かなくなっても入力が残り続けない)。
	CameraTargetInput ConsumeCameraInput() {
		const CameraTargetInput result = input_;
		input_ = CameraTargetInput{};
		return result;
	}

	// 高いほど優先度が高い
	void SetPriority(const float priority) {
		if (priority_ == priority) return;
		priority_ = priority;
		NotifyChanged();
	}
	float GetPriority() const { return priority_; }

	void SetCameraId(int cameraId) {
		if (cameraId_ == cameraId) return;
		cameraId_ = cameraId;
		NotifyChanged();
	}
	int GetCameraId() const { return cameraId_; }

private:
	// コンテキスト未設定(Awake前のSetConfig等)のときは何もしない。Awakeで改めて発行される。
	void NotifyChanged() {
		const SceneContext* ctx = GetOwner()->GetContext();
		if (ctx == nullptr || ctx->eventBus == nullptr) return; // ★シーンバスの取得経路(要確認)
		Events::PublishCameraTargetChanged(*ctx->eventBus, this);
	}

	Math::Vector3 offset_ = CameraTargetConfig{}.offset;
	float priority_ = 0.0f;
	int cameraId_ = 0;
	CameraTargetInput input_;
	TransformComponent* transform_ = nullptr;
};
