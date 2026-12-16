#pragma once
#include "Application/Components/GamePlay/Camera/CameraComponent.h"
#include "Application/Core/EventBus/Events/CameraEvents.h"

// アクティブカメラの切り替えと、シェイクイベントの受け口。
class CameraSystem {
public:
	CameraSystem(ObjectManager& objManager) : objManager_(objManager) {
		auto bus = objManager.GetSceneEventBus();
		subscriptions_.emplace_back(bus->SubscribeScoped<Events::CameraShake>(
			[this](const Events::CameraShake& e) { OnCameraShake(e); }));
	}

	// 明示的にアクティブカメラを切り替える。
	void SwitchTo(CameraComponent* camera) { objManager_.SetActiveCamera(camera); }

private:
	void OnCameraShake(const Events::CameraShake& e)
	{
		CameraComponent* camera = objManager_.GetActiveCamera();
		if (camera == nullptr) return;

		camera->AddTrauma(e.trauma, e.presetId);
	}

	ObjectManager& objManager_;

	std::vector<ScopedSubscriber> subscriptions_;
};
