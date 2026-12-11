#pragma once
#include <string>
#include "CameraOrbitComponent.h"
#include "CameraZoomComponent.h"
#include "CameraDirectorComponent.h"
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
		zoom_ = GetOwner()->GetComponent<CameraZoomComponent>();       // 任意
		director_ = GetOwner()->GetComponent<CameraDirectorComponent>(); // 任意

		inputLockSub_ = GLOBALEVENT->SubscribeScoped<Events::InputLockChanged>(
			[this](const Events::InputLockChanged& e) { inputLocked_ = e.locked; });
	}

	// ズームに使う入力軸の名前。空(既定)ならズーム入力は無効。
	// 軸のy成分(ホイール等、正で寄る)を使う。
	void SetZoomAxisName(std::string name) { zoomAxisName_ = std::move(name); }

	void PreUpdate(float deltaTime) override
	{
		// 入力ロック中、またはイベントカメラが入力を止めている間は、
		// 停止中(deltaTimeが0)でも0を渡して視点を動かさない
		const bool blocked = inputLocked_ || (director_ != nullptr && director_->IsInputBlocked());

		if (orbit_ != nullptr) {
			if (blocked) {
				orbit_->SetLookDelta(Math::Vector2::Zero);
			}
			else if (deltaTime != 0) {
				// --- マウス視点回転 -----------------------------------------
				orbit_->SetLookDelta(KdInputManager::Instance().GetAxisState("Look"));
			}
		}

		// --- ズーム(ロック中も有効) -----------------------------------
		if (zoom_ != nullptr && !zoomAxisName_.empty() && !blocked && deltaTime != 0) {
			zoom_->AddZoomInput(KdInputManager::Instance().GetAxisState(zoomAxisName_).y);
		}
	}

private:
	CameraOrbitComponent* orbit_ = nullptr;
	CameraZoomComponent* zoom_ = nullptr;
	CameraDirectorComponent* director_ = nullptr;

	bool inputLocked_ = false;
	std::string zoomAxisName_;
	ScopedSubscriber inputLockSub_;
};
