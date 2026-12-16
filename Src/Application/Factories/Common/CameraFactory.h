#pragma once

#include "Application/Components/GamePlay/Camera/CameraRigConfig.h"

class GameObject;
class ObjectManager;

class CameraFactory {
public:
	CameraFactory() = default;
	~CameraFactory() = default;

	// コピー・ムーブ禁止
	CameraFactory(const CameraFactory&) = delete;
	CameraFactory& operator=(const CameraFactory&) = delete;

	// カメラのGameObjectを生成する。追従対象は指定しない
	// (対象は、カメラが生成後にシーン内のCameraTargetComponentから自分で決める)。
	GameObject* CreateCamera(ObjectManager& objectManager, const CameraRigConfig& config = {});

	// 既存のGameObjectにカメラ構成を組み立てる。
	// データ駆動(コンポーネント登録の"CameraRig")から呼ぶための入口。
	static void BuildRig(GameObject* camera, const CameraRigConfig& config);
};
