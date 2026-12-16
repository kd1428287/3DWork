#include "CameraFactory.h"
#include "Application/Components/GamePlay/Camera/CameraComponent.h"

namespace
{
	// カメラプロファイルのJSON。データの配置場所に合わせて変更すること
	constexpr const char* kCameraProfilePath = "Asset/Data/Camera/camera_profiles.json";
}

GameObject* CameraFactory::CreateCamera(ObjectManager& objectManager, const CameraRigConfig& config)
{
	GameObject* camera = objectManager.Instantiate("camera");
	BuildRig(camera, config);
	return camera;
}

void CameraFactory::BuildRig(GameObject* camera, const CameraRigConfig& config)
{
	CameraRigConfig resolved = config;
	if (resolved.profilePath.empty()) resolved.profilePath = kCameraProfilePath;

	// アクティブカメラへの登録、追従対象の検索、プロファイルの読み込みは、
	// すべてCameraComponent側が行う。
	camera->AddComponent<TransformComponent>();
	camera->AddComponent<CameraComponent>()->Configure(resolved);
}
