#pragma once

#include "../BaseScene/BaseScene.h"
#include "Application/Core/EventBus/Events/AudioEvents.h"

class EffectDispatcher;
class EffectService;
class SlashTrailDispatcher;
class ShapeEffectDispatcher;
class WindShellDispatcher;

class InputSystem;
class TimeScaleSystem;
class CameraSystem;
class ColliderRegistry;
class CollisionSystem;
class RaycastSystem;

class PrefabCatalog;
class PrefabSpawner;
class AttackSpawnService;

class GameObject;
class ResultController;
class ResultView;

class GameScene : public BaseScene
{
public:

	GameScene();
	~GameScene() override;

private:

	// BaseScene::Updateは非virtualなので、シーン固有の処理はこちらに書く
	// (systemManager_->Update()が終わった後に呼ばれる)
	void OnUpdate(float deltaTime) override;
	void OnPreDraw(float deltaTime) override;
	void OnDrawEffects() override;
	void OnDrawBright() override;
	void OnDrawSprite() override;

	// SceneManagerがEnter()経由で呼ぶ。コンストラクタからは呼ばない
	void OnEnter() override;
	void OnExit() override;

	// OnEnter()の内訳。呼び出し順に依存があるので順番を変えない
	void BuildWorld();
	void BuildSystems();
	void SetupEnvironment();

	// ボス撃破後のリザルト演出(別シーンにせずGameScene内で完結させる)
	void SetupResult();
	void WatchEnemy(GameObject& enemy);
	void OnEnemyDied();
	bool PollConfirm();

	std::unique_ptr<EffectDispatcher> effectDispatcher_ = nullptr;
	std::unique_ptr<SlashTrailDispatcher> slashTrailDispatcher_ = nullptr;
	std::unique_ptr<ShapeEffectDispatcher> shapeEffectDispatcher_ = nullptr;
	std::unique_ptr<EffectService> effectService_ = nullptr;
	std::unique_ptr<WindShellDispatcher> windShellDispatcher_ = nullptr;
	std::unique_ptr<InputSystem> inputSystem_ = nullptr;
	std::unique_ptr<TimeScaleSystem> timeScaleSystem_ = nullptr;
	std::unique_ptr<CameraSystem> cameraSystem_ = nullptr;
	std::unique_ptr<ColliderRegistry> colliderRegistry_ = nullptr;
	std::unique_ptr<CollisionSystem> collisionSystem_ = nullptr;
	// 後のものが前のものを参照するため、この順で宣言する
	std::unique_ptr<PrefabCatalog> attackPrefabs_ = nullptr;
	std::unique_ptr<PrefabSpawner> prefabSpawner_ = nullptr;
	std::unique_ptr<AttackSpawnService> attackSpawnService_ = nullptr;

	std::unique_ptr<ResultController> result_ = nullptr;
	std::unique_ptr<ResultView> resultView_ = nullptr;
	int aliveEnemies_ = 0;
	bool prevConfirm_ = false;

	SoundHandle bgm_;
};