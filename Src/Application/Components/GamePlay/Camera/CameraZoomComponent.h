#pragma once

// ============================================================
// カメラのズーム倍率を保持するだけのコンポーネント。
// 倍率はカメラ距離に掛かる(1.0=標準、小さいほど寄る、大きいほど引く)。
// なめらかな遷移はCameraFollowComponent側のArmParams平滑化が担うので、
// ここでは目標倍率を即座に書き換えるだけでよい。
//
// 入力はCameraInputComponent::SetZoomAxisName()で配線する。
// スクリプト/イベントからはSetZoomScale()を直接呼んでもよい。
// ============================================================
class CameraZoomComponent : public ComponentBase {
public:
	explicit CameraZoomComponent(GameObject* owner) : ComponentBase(owner) {}

	// 入力量(ホイール量など、正で寄る)を倍率へ反映する。指数で効かせるので
	// どの倍率でも同じ操作量で同じ比率だけ変わる。
	void AddZoomInput(float delta) {
		if (delta == 0.0f) return;
		SetZoomScale(zoomScale_ * std::exp(-delta * inputSensitivity_));
	}

	void SetZoomScale(float scale) { zoomScale_ = std::clamp(scale, minScale_, maxScale_); }
	void ResetZoom() { zoomScale_ = 1.0f; }
	float GetZoomScale() const { return zoomScale_; }

	void SetLimits(float minScale, float maxScale) {
		minScale_ = std::min(minScale, maxScale);
		maxScale_ = std::max(minScale, maxScale);
		zoomScale_ = std::clamp(zoomScale_, minScale_, maxScale_);
	}

	// 入力1単位あたりの変化の強さ
	void SetInputSensitivity(float sensitivity) { inputSensitivity_ = sensitivity; }

private:
	float zoomScale_ = 1.0f;
	float minScale_ = 0.4f;
	float maxScale_ = 2.0f;
	float inputSensitivity_ = 0.1f;
};
