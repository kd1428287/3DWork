#include "CameraFactory.h"
#include "Application/Components/GamePlay/Camera/CameraComponent.h"
#include "Application/Components/GamePlay/Camera/CameraFollowComponent.h"
#include "Application/Components/GamePlay/Camera/CameraViewComponent.h"
#include "Application/Components/GamePlay/Camera/CameraOrbitComponent.h"
#include "Application/Components/GamePlay/Camera/CameraTargetComponent.h"
#include "Application/Components/GamePlay/Camera/CameraCollisionComponent.h"
#include "Application/Components/GamePlay/Camera/CameraShakeComponent.h"
#include "Application/Components/GamePlay/Camera/CameraInputCompoent.h"
#include "Application/Components/GamePlay/Camera/CameraProfileControllerComponent.h"

namespace
{
	// カメラプロファイルのJSON。データの配置場所に合わせて変更すること
	constexpr const char* kCameraProfilePath = "Asset/Data/Camera/camera_profiles.json";
}

GameObject* CameraFactory::CreateCamera(ObjectManager& objectManager, GameObject* target, int ownerCameraId, const std::string& profilePath)
{
	CameraTargetComponent* targetComponent = target ? target->GetComponent<CameraTargetComponent>() : nullptr;
	return CreateCamera(objectManager, targetComponent, ownerCameraId, profilePath);
}

GameObject* CameraFactory::CreateCamera(ObjectManager& objectManager, CameraTargetComponent* target, int ownerCameraId, const std::string& profilePath)
{
	GameObject* camera = objectManager.Instantiate("camera");
	camera->AddComponent<TransformComponent>();
	auto* cameraC = camera->AddComponent<CameraComponent>();
	auto* follow = camera->AddComponent<CameraFollowComponent>();
	camera->AddComponent<CameraOrbitComponent>();
	camera->AddComponent<CameraViewComponent>();
	follow->SetTarget(Handle<CameraTargetComponent>(target));
	follow->SetDistance(3.5f);
	auto* collision = camera->AddComponent<CameraCollisionComponent>(); // Followより後
	collision->SetPivotTarget(Handle<CameraTargetComponent>(target));
	collision->SetPivotOffset(Math::Vector3(0.f, 0.f, 0.f));
	collision->SetSweepRadius(0.3f);
	objectManager.SetActiveCamera(cameraC);
	auto* shake = camera->AddComponent<CameraShakeComponent>();
	shake->SetRotationAmplitude({ 0.1f,0.1f,0.15f });
	camera->AddComponent<CameraInputComponent>();

	// カメラプロファイル。読み込みに成功すると、上のsetterの値はプロファイルの内容で置き換わる。
	// 失敗した場合は何も起きず、上のsetterの値がそのまま使われる(原因はLoader側が警告する)
	auto* profileController = camera->AddComponent<CameraProfileControllerComponent>();
	const std::string path = profilePath.empty() ? std::string(kCameraProfilePath) : profilePath;
	profileController->LoadProfiles(path);

	return camera;
}
