#pragma once
#include "CameraOrbitComponent.h"
#include "Application/Core/EventBus/Events/TimeScaleEvents.h"
#include "Application/Core/EventBus/EventBus.h"
#include "Application/Core/EventBus/Events/InputLockEvents.h"

class CameraInputComponent : public ComponentBase
{
public:
	explicit CameraInputComponent(GameObject* owner) :ComponentBase(owner) {}

	void Awake() override
	{
		orbit_ = GetOwner()->GetComponent<CameraOrbitComponent>();

		inputLockSub_ = GLOBALEVENT->SubscribeScoped<Events::InputLockChanged>(
			[this](const Events::InputLockChanged& e) { inputLocked_ = e.locked; });
	}

	void PreUpdate(float deltaTime) override
	{
		if (orbit_ == nullptr) return;

		// ロック中は、停止中(deltaTimeが0)でも0を渡して視点を動かさない
		if (inputLocked_) {
			orbit_->SetLookDelta(Math::Vector2::Zero);
			return;
		}

		// --- マウス視点回転 -----------------------------------------
		if (deltaTime != 0) orbit_->SetLookDelta(KdInputManager::Instance().GetAxisState("Look"));
	}

private:
	CameraOrbitComponent* orbit_ = nullptr;

	bool inputLocked_ = false;
	ScopedSubscriber inputLockSub_;
};