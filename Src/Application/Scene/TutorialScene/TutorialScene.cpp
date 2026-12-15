#include "TutorialScene.h"
#include <algorithm>
#include "Application/main.h"
#include "Application/Core/Scene/SceneManager.h"

// system
#include "Application/Systems/InputSystem.h"
#include "Application/Systems/GamePlay/TimeScaleSystem.h"
#include "Application/Systems/GamePlay/CameraSystem.h"
#include "Application/Systems/Collision/ColliderRegistry.h"
#include "Application/Systems/Collision/CollisionSystem.h"
#include "Application/Effect/Particle/EffectDispatcher.h"
#include "Application/Effect/SlashTrail/SlashTrailDispatcher.h"
#include "Application/Effect/Shape/ShapeEffectDispatcher.h"
#include "Application/Effect/Common/EffectService.h"
#include "Application/Effect/Shell/WindShellDispatcher.h"

// factory
#include "Application/Factories/Prefab/PrefabFactory.h"
#include "Application/Factories/Prefab/PrefabCatalog.h"
#include "Application/Factories/Prefab/PrefabSpawner.h"

// definitions
#include "Application/Definitions/Map/SpawnMarker.h"

// component
#include "Application/Components/GamePlay/Character/Player/PlayerStatusController.h"

// tutorial
#include "Application/Systems/GamePlay/Tutorial/TutorialManager.h"
#include "Application/Systems/GamePlay/Tutorial/TutorialDataTable.h"

// event
#include "Application/Core/EventBus/Events/SceneEvents.h"

namespace
{
	constexpr const char* kDefaultPlayerPrefab = "Asset/Data/Game/Character/Player.json";
	constexpr const char* kTutorialBgm = "Asset/Sounds/Game/Magatukami.wav";
	constexpr float kBgmFadeIn = 2.0f;
	constexpr float kBgmFadeOut = 1.0f;

	constexpr int kSkipKey = VK_RETURN;

	// Prefabを生成する。markerがあれば位置・向きを上書きし、読み込み失敗時はnullptr
	GameObject* SpawnPrefab(ObjectManager& om, const std::string& path, const SpawnMarkerDef* marker = nullptr)
	{
		PrefabDefinition def;
		if (!PrefabFactory::LoadFromFile(path, def)) return nullptr;
		if (marker)
		{
			def.pos = marker->position;
			def.rotation = marker->rotation;
		}
		return PrefabFactory::Create(om, def);
	}

	// 最初のPlayerマーカーに生成し、できなければPrefab既定位置に生成する
	GameObject* SpawnPlayer(ObjectManager& om, const std::vector<SpawnMarkerDef>& markers)
	{
		const auto it = std::find_if(markers.begin(), markers.end(),
			[](const SpawnMarkerDef& m) { return m.role == SpawnRole::Player; });

		if (it != markers.end())
		{
			const std::string path = it->prefab.empty() ? kDefaultPlayerPrefab : it->prefab;
			if (GameObject* player = SpawnPrefab(om, path, &*it)) return player;
		}

		std::cerr << "[Spawn] player marker unavailable. using prefab default position" << std::endl;
		return SpawnPrefab(om, kDefaultPlayerPrefab);
	}
}

TutorialScene::TutorialScene() = default;

TutorialScene::~TutorialScene() = default;

void TutorialScene::OnEnter()
{
	LoadSceneData("Tutorial");
	BuildWorld();
	BuildSystems();
	ApplyEnvironment();
	SetupTutorial();
	Application::Instance().ShowCursolEnable(false);

	// 明転(In)に合わせてBGMをフェードイン再生
	bgm_ = Events::PublishSoundPlayEvent(*GLOBALEVENT, kTutorialBgm, true, 1.0f, 0.0f, kBgmFadeIn);
}

void TutorialScene::OnExit()
{
	// Stateが参照する基盤やシステムが生きているうちに終了させる
	if (tutorialManager_) { tutorialManager_->Finalize(); }

	Events::PublishSoundFadeOutEvent(*GLOBALEVENT, bgm_, kBgmFadeOut);

	KdInputManager::Instance().SetAxisConfineToWindowCenter("Look", false);
	Application::Instance().ShowCursolEnable(true);
}

void TutorialScene::OnUpdate(float deltaTime)
{
	if (leaving_) return;

	// 押下状態を保つため毎フレーム呼び、説明の表示中は結果を捨てる(決定キーと共用のため)
	const bool skip = PollSkip();
	if (skip && !tutorialManager_->IsGuideRunning())
	{
		skipped_ = true;
		tutorialManager_->Skip();
	}

	tutorialManager_->Update(deltaTime);
	if (!tutorialManager_->IsFinished()) return;

	// スキップは即遷移、通常完了は余韻の分だけ待つ
	exitTimer_ += deltaTime;
	if (!skipped_ && exitTimer_ < exitDelay_) return;

	leaving_ = true;
	GLOBALEVENT->Publish(Events::SceneChangeRequest(SceneType::Game, true));
}

void TutorialScene::OnPreDraw(float deltaTime)
{
	effectDispatcher_->Update(deltaTime);
	windShellDispatcher_->Update(deltaTime);
}

void TutorialScene::OnDrawEffects()
{
	effectDispatcher_->Draw(ParticleDrawPass::Default);
	slashTrailDispatcher_->Draw(ParticleDrawPass::Default);
	shapeEffectDispatcher_->Flush(ParticleDrawPass::Default);
	windShellDispatcher_->Draw(ParticleDrawPass::Default);
	effectDispatcher_->DrawLiquid();
}

void TutorialScene::OnDrawBright()
{
	effectDispatcher_->Draw(ParticleDrawPass::Bright);
	slashTrailDispatcher_->Draw(ParticleDrawPass::Bright);
	shapeEffectDispatcher_->Flush(ParticleDrawPass::Bright);
}

void TutorialScene::BuildWorld()
{
	// 敵はチュートリアル側で生成するので、ここではプレイヤーのみ
	const auto markers = BuildMap();

	// プレイヤーがバスを購読できるよう、生成より先に準備する
	SetupSlashTrail();
	player_ = SpawnPlayer(*objManager_, markers);

	CreateCamera(player_);

	LoadUI("GameHud");
}

void TutorialScene::SetupSlashTrail()
{
	// GameSceneと同じ手順。プレイヤーの武器が参照するので生成より先に行う
	slashTrailDispatcher_ = std::make_unique<SlashTrailDispatcher>();
	slashTrailDispatcher_->Init();
	SlashTrailParams params;
	slashTrailDispatcher_->RegisterDefinition("Sword", params);
	objManager_->SetDispatcher(slashTrailDispatcher_.get());
}

void TutorialScene::BuildSystems()
{
	KdInputManager::Instance().SetAxisConfineToWindowCenter("Look", true);

	cameraSystem_ = std::make_unique<CameraSystem>(*objManager_);

	inputSystem_ = std::make_unique<InputSystem>(*localBus_);

	colliderRegistry_ = std::make_unique<ColliderRegistry>();
	collisionSystem_ = std::make_unique<CollisionSystem>();

	effectDispatcher_ = std::make_unique<EffectDispatcher>();
	effectDispatcher_->Init();
	objManager_->SetEffectDispatcher(effectDispatcher_.get());

	shapeEffectDispatcher_ = std::make_unique<ShapeEffectDispatcher>();
	shapeEffectDispatcher_->Init();
	objManager_->SetShapeEffectDispatcher(shapeEffectDispatcher_.get());

	effectService_ = std::make_unique<EffectService>(*localBus_, *objManager_, *effectDispatcher_, *shapeEffectDispatcher_);

	windShellDispatcher_ = std::make_unique<WindShellDispatcher>();
	windShellDispatcher_->Init(*localBus_);
	windShellDispatcher_->RegisterPreset("EnemyAura", WindShellPreset::EnemyAura());
	windShellDispatcher_->RegisterPreset("Charge", WindShellPreset::Charge());
	windShellDispatcher_->RegisterPreset("ArmInk", WindShellPreset::ArmInk());

	timeScaleSystem_ = std::make_unique<TimeScaleSystem>(*localBus_, *objManager_);

	// 更新順はここで一括管理する
	systemManager_->SetExecutionOrder(
		[this](float dt) { inputSystem_->Update(dt); },
		[this](float dt) { timeScaleSystem_->Update(dt); },
		[this](float dt) { objManager_->PreUpdate(dt); },
		[this](float dt) { objManager_->Update(dt); },
		[this](float dt) { colliderRegistry_->Refresh(*objManager_); },
		[this](float dt) { collisionSystem_->Update(*colliderRegistry_); },
		[this](float dt) { slashTrailDispatcher_->Update(dt); },
		[this](float dt) { effectService_->Update(); },
		[this](float dt) { objManager_->PostUpdate(dt); },
		[this](float dt) { objManager_->Flush(); }
	);
}

void TutorialScene::SetupTutorial()
{
	// TODO: 各フェーズの設定値(座標、回数など)はTutorialDataTableで調整する
	TutorialConfig config = TutorialDataTable::Create();

	// カタログはスポナーより長く生きる必要がある
	prefabCatalog_ = std::make_unique<PrefabCatalog>(config.prefabPaths.at("TutorialAttackerEnemy"));
	prefabSpawner_ = std::make_unique<PrefabSpawner>(*prefabCatalog_, *objManager_);

	// 画面は非表示で読み込み、Stateの要求で表示する
	for (const std::string& screen : config.CollectUIScreens()) { LoadUI(screen, false); }

	TutorialContext context{};
	context.player = player_;
	context.playerStatus = player_ ? player_->GetComponent<PlayerStatusController>() : nullptr;
	context.prefabSpawner = prefabSpawner_.get();
	context.sceneBus = localBus_.get();

	tutorialManager_ = std::make_unique<TutorialManager>();
	tutorialManager_->Initialize(context, config);
	exitDelay_ = config.exitDelay;
}

bool TutorialScene::PollSkip()
{
	// 非アクティブ時はキー入力を拾わない
	const bool now = GetForegroundWindow() == Application::Instance().GetWindowHandle()
		&& (GetAsyncKeyState(kSkipKey) & 0x8000) != 0;
	const bool pressed = now && !prevSkip_;
	prevSkip_ = now;
	return pressed;
}
