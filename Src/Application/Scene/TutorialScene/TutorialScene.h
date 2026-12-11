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

class GameObject;
class PrefabCatalog;
class PrefabSpawner;
class TutorialManager;

class TutorialScene : public BaseScene
{
public:

	TutorialScene();
	~TutorialScene() override;

private:

	// BaseScene::Updateは非virtualなので、シーン固有の処理はこちらに書く
	// (systemManager_->Update()が終わった後に呼ばれる)
	void OnUpdate(float deltaTime) override;
	void OnPreDraw(float deltaTime) override;
	void OnDrawEffects() override;
	void OnDrawBright() override;

	// SceneManagerがEnter()経由で呼ぶ。コンストラクタからは呼ばない
	void OnEnter() override;
	void OnExit() override;

	// OnEnter()の内訳。呼び出し順に依存があるので順番を変えない
	void BuildWorld();
	void SetupSlashTrail();	// BuildWorld()内で、プレイヤー生成より先に呼ぶ
	void BuildSystems();
	void SetupEnvironment();
	void SetupTutorial();

	// スキップキーを押した瞬間だけtrue
	bool PollSkip();

	std::unique_ptr<EffectDispatcher> effectDispatcher_ = nullptr;
	std::unique_ptr<SlashTrailDispatcher> slashTrailDispatcher_ = nullptr;
	std::unique_ptr<ShapeEffectDispatcher> shapeEffectDispatcher_ = nullptr;
	std::unique_ptr<EffectService> effectService_ = nullptr;	// 各Dispatcherを参照するので、それらより後ろに置く
	std::unique_ptr<WindShellDispatcher> windShellDispatcher_ = nullptr;
	std::unique_ptr<InputSystem> inputSystem_ = nullptr;
	std::unique_ptr<TimeScaleSystem> timeScaleSystem_ = nullptr;
	std::unique_ptr<CameraSystem> cameraSystem_ = nullptr;
	std::unique_ptr<ColliderRegistry> colliderRegistry_ = nullptr;
	std::unique_ptr<CollisionSystem> collisionSystem_ = nullptr;

	GameObject* player_ = nullptr;	// 所有はobjManager_。チュートリアルの依存として渡す

	// 宣言順の逆に破棄される。カタログ→スポナー→マネージャの順に並べる
	std::unique_ptr<PrefabCatalog> prefabCatalog_ = nullptr;
	std::unique_ptr<PrefabSpawner> prefabSpawner_ = nullptr;

	// 他のメンバを参照するので末尾に置く(最初に破棄される)
	std::unique_ptr<TutorialManager> tutorialManager_ = nullptr;

	bool prevSkip_ = true;	// 遷移前から押されているキーは無視する
	bool leaving_ = false;	// 遷移要求の多重発行を防ぐ
	bool skipped_ = false;	// スキップで終了したか(待たずに遷移する)
	float exitDelay_ = 0.0f;	// 完了から遷移要求までの待ち時間
	float exitTimer_ = 0.0f;	// 完了後の経過時間

	SoundHandle bgm_;
};
