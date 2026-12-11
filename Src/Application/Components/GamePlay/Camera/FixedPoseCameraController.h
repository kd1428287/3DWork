#pragma once
#include "CameraDirectorComponent.h"

// ============================================================
// 検証用: 固定姿勢を返すだけのコントローラ。
// CameraDirectorComponentのスタック/ブレンド/解放の動作確認に使う。
// durationを指定すると、その秒数でEvaluateがfalseを返して自動終了する。
//
// 使用例(デバッグキー等から):
//   CameraRequest req;
//   req.controller = std::make_shared<FixedPoseCameraController>(pose, 3.0f);
//   req.priority = 10;
//   director->Push(std::move(req));
// ============================================================
class FixedPoseCameraController : public ICameraController {
public:
	explicit FixedPoseCameraController(const CameraPose& pose, float duration = 0.0f)
		: pose_(pose), duration_(duration) {}

	void OnEnter(const CameraContext&) override { elapsed_ = 0.0f; }

	bool Evaluate(const CameraContext& ctx, CameraPose& out) override {
		out = pose_;
		if (duration_ <= 0.0f) return true; // 明示的にReleaseされるまで続く

		elapsed_ += ctx.dt;
		return elapsed_ < duration_;
	}

private:
	CameraPose pose_;
	float duration_ = 0.0f;
	float elapsed_ = 0.0f;
};
