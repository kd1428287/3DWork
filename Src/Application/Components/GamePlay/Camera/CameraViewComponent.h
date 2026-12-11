#pragma once
#include "CameraComponent.h"

// 描画前にカメラ情報をシェーダーに転送
// アクティブカメラ(SceneContext::activeCamera)の場合のみ転送する。
// カメラが複数存在しても、アクティブでないカメラが上書きしてしまうことはない。
class CameraViewComponent : public ComponentBase, public IRenderable
{
public:
	explicit CameraViewComponent(GameObject* owner) : ComponentBase(owner) {}

	void Awake() override {
		transform_ = GetOwner()->GetComponent<TransformComponent>();
		camera_ = GetOwner()->GetComponent<CameraComponent>();
	}

	void PreDraw()override
	{
		if (!camera_ || !transform_) { return; }

		if (const SceneContext* ctx = GetOwner()->GetContext()) {
			if (ctx->activeCamera != nullptr && ctx->activeCamera != camera_) { return; }
		}

		camera_->GetCamera().SetCameraMatrix(transform_->GetWorldMatrix());
		camera_->GetCamera().SetToShader();
	}

protected:
	TransformComponent* transform_ = nullptr;
	CameraComponent* camera_ = nullptr;
};
