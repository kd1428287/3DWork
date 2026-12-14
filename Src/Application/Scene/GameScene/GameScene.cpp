#include "GameScene.h"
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
#include "Application/Systems/GamePlay/AttackSpawnService.h"


// factory
#include "Application/Factories/Prefab/PrefabFactory.h"
#include "Application/Factories/GamePlay/Map/TerrainFactory.h"
#include "Application/Factories/Common/CameraFactory.h"
#include "Application/Factories/Prefab/PrefabCatalog.h"
#include "Application/Factories/Prefab/PrefabSpawner.h"
#include <filesystem>

// definitions
#include "Application/Definitions/Loaders/MapLoader.h"

// result
#include "Application/Systems/GamePlay/ResultController.h"
#include "Application/Systems/GamePlay/ResultView.h"

// event
#include "Application/Core/EventBus/Events/CombatEvents.h"
#include "Application/Core/EventBus/Events/SceneEvents.h"
#include "Application/Core/EventBus/Events/TimeScaleEvents.h"
#include "Application/Core/EventBus/Events/InputLockEvents.h"
#include "Application/Core/EventBus/Events/UIScreenEvents.h"

namespace
{
	constexpr const char* kDefaultPlayerPrefab = "Asset/Data/Game/Player.json";

	// 攻撃判定Prefabの置き場所(ファイル名がidになる)
	constexpr const char* kAttackPrefabDir = "Asset/Data/Game/AttackObjects";

	// BGM関連
	constexpr const char* kGameBgm = "Asset/Sounds/Game/Magatukami.wav";
	constexpr float kBgmFadeIn = 2.0f;
	constexpr float kBgmFadeOut = 1.0f;

	// リザルト・水墨画演出関連
	constexpr int kResultFontNo = 0;                // 衡山毛筆のKdFontManager登録番号
	constexpr float kResultTimeScale = 0.1f;        // 撃破後のスロー倍率
	const Math::Vector2 kInkCenter = { 0.5f, 0.5f }; // 墨が広がる起点(画面中央)
	constexpr const char* kHudScreen = "GameHud";   // 撃破時に消すHUDの画面名
	constexpr float kHudFadeOut = 0.5f;             // HUDが消えるまでの秒数

#ifdef _DEBUG
	// ShapeEffect検証用(確認後に削除)
	const Math::Vector3 kShapeTestCenter = { 0.0f, 3.5f, 0.0f };					// プレイヤー付近へ合わせる

#endif

	// フォルダ内のJSONを「ファイル名 → パス」で集める。フォルダが無ければ空
	std::unordered_map<std::string, std::string> CollectPrefabPaths(const char* dir)
	{
		std::unordered_map<std::string, std::string> paths;
		std::error_code error;
		for (const auto& entry : std::filesystem::directory_iterator(dir, error)) {
			if (entry.path().extension() != ".json") continue;
			paths[entry.path().stem().string()] = entry.path().generic_string();
		}
		return paths;
	}

	// マーカーの位置・向きでPrefabを生成する。読み込みに失敗したらnullptr
	GameObject* SpawnAtMarker(ObjectManager& om, const std::string& path, const SpawnMarkerDef& m)
	{
		PrefabDefinition def;
		if (!PrefabFactory::LoadFromFile(path, def)) return nullptr;
		def.pos = m.position;
		def.rotation = m.rotation;
		return PrefabFactory::Create(om, def);
	}
}

GameScene::GameScene() = default;

GameScene::~GameScene() = default;

void GameScene::OnUpdate(float deltaTime)
{
#ifdef _DEBUG
	// 開発用: F7で撃破扱いにして演出を確認する
	if (GetAsyncKeyState(VK_F7) & 0x8000) { result_->Start(); }

	// ShapeEffect検証用(確認後に削除)
	// F8：Alpha版を発生。F9：Add版を1.2秒で強制終了する設定で発生
	{
		static bool prevF8 = false;
		static bool prevF9 = false;

		const bool f8 = (GetAsyncKeyState(VK_F8) & 0x8000) != 0;
		const bool f9 = (GetAsyncKeyState(VK_F9) & 0x8000) != 0;

		auto spawn = [this](const char* name, const Math::Vector3& pos, float maxDuration)
		{
			Events::PlayEffect e;
			e.name = name;
			e.position = pos;
			e.maxDuration = maxDuration;
			localBus_->Publish(e);
		};

		if (f8 && !prevF8) { spawn("ShapeTestAlpha", kShapeTestCenter, 0.0f); }
		if (f9 && !prevF9) { spawn("ShapeTestAdd", kShapeTestCenter + Math::Vector3(0.0f, 0.0f, 2.0f), 1.2f); }
		prevF8 = f8;
		prevF9 = f9;
	}

	// WindShell検証用(確認後に削除)
	// テンキー1：EnemyAura(カプセル)、テンキー2：Charge(球)を発生。以後は毎フレーム位置・軸・進行度を更新し続ける
	{
		static bool prevKey1 = false;
		static bool prevKey2 = false;
		static float windTime = 0.0f;

		const bool key1 = (GetAsyncKeyState('1') & 0x8000) != 0;
		const bool key2 = (GetAsyncKeyState('2') & 0x8000) != 0;

		windTime += deltaTime;

		const Math::Vector3 posA = kShapeTestCenter + Math::Vector3(-2.0f, 0.0f, 0.0f);
		const Math::Vector3 posB = kShapeTestCenter + Math::Vector3(2.0f, 0.0f, 0.0f);

		// カプセルの軸は水平付近でぐるぐる回す(90度/秒)。球の進行度は3秒で0→1を繰り返す
		const float angle = windTime * DirectX::XM_PIDIV2;
		Math::Vector3 axisA(cosf(angle), 0.3f, sinf(angle));
		axisA.Normalize();
		const float progressB = fmodf(windTime, 3.0f) / 3.0f;

		if (key1 && !prevKey1) { Events::PublishWindShellAttach(*localBus_, "wind_test_a", "EnemyAura", posA, axisA); }
		if (key2 && !prevKey2) { Events::PublishWindShellAttach(*localBus_, "wind_test_b", "Charge", posB, Math::Vector3::Up); }
		prevKey1 = key1;
		prevKey2 = key2;

		Events::PublishWindShellUpdate(*localBus_, "wind_test_a", posA, axisA, 0.0f);
		Events::PublishWindShellUpdate(*localBus_, "wind_test_b", posB, Math::Vector3::Up, progressB);
	}
#endif

	result_->Update(deltaTime, PollConfirm());

	// リザルト進行度に応じた水墨画風ポストプロセスの更新
	KdShaderManager::Instance().m_postProcessShader.SetInkWash(result_->GetInkProgress(), kInkCenter, result_->GetTime());
}

void GameScene::OnPreDraw(float deltaTime)
{
	effectDispatcher_->Update(deltaTime);
	windShellDispatcher_->Update(deltaTime);
}

void GameScene::OnDrawEffects()
{
	effectDispatcher_->Draw(ParticleDrawPass::Default);
	slashTrailDispatcher_->Draw(ParticleDrawPass::Default);
	shapeEffectDispatcher_->Flush(ParticleDrawPass::Default);
	windShellDispatcher_->Draw(ParticleDrawPass::Default);
	effectDispatcher_->DrawLiquid();
}

void GameScene::OnDrawBright()
{
	effectDispatcher_->Draw(ParticleDrawPass::Bright);
	slashTrailDispatcher_->Draw(ParticleDrawPass::Bright);
	shapeEffectDispatcher_->Flush(ParticleDrawPass::Bright);
}

void GameScene::OnDrawSprite()
{
	// リザルト演出用UIの描画
	resultView_->Draw(*result_);
}

void GameScene::OnEnter()
{
	SetupResult();
	BuildWorld();
	BuildSystems();
	SetupEnvironment();
	Application::Instance().ShowCursolEnable(false);

	// 明転(In)に合わせてBGMをフェードイン再生
	bgm_ = Events::PublishSoundPlayEvent(*GLOBALEVENT, kGameBgm, true, 1.0f, 0.0f, kBgmFadeIn);
}

void GameScene::OnExit()
{
	// BGMのフェードアウト
	Events::PublishSoundFadeOutEvent(*GLOBALEVENT, bgm_, kBgmFadeOut);

	// ポストプロセスは共有なので、次のシーンへ水墨画化を持ち越さない
	KdShaderManager::Instance().m_postProcessShader.SetInkWash(0.0f, kInkCenter, 0.0f);

	KdInputManager::Instance().SetAxisConfineToWindowCenter("Look", false);
	Application::Instance().ShowCursolEnable(true);
}

void GameScene::BuildWorld()
{
	// 地形・マップ(スポーンマーカーはここで回収し、生成は後段で行う)
	TerrainFactory terrainFactory;
	terrainFactory.CreateSkydome(*objManager_, 0);

	std::vector<SpawnMarkerDef> markers;
	MapLoader loader;
	loader.LoadMapFromJson("Asset/Data/Map/MapData.json", *objManager_, terrainFactory, &markers);

	slashTrailDispatcher_ = std::make_unique<SlashTrailDispatcher>();
	slashTrailDispatcher_->Init();
	SlashTrailParams params;
	slashTrailDispatcher_->RegisterDefinition("Sword", params);
	objManager_->SetDispatcher(slashTrailDispatcher_.get());

	// 敵
	for (const auto& m : markers)
	{
		if (m.role == SpawnRole::None)
		{
			std::cerr << "[Spawn] marker " << m.id << " has no valid role" << std::endl;
			continue;
		}
		if (m.role != SpawnRole::Enemy) continue;

		GameObject* enemy = m.prefab.empty() ? nullptr : SpawnAtMarker(*objManager_, m.prefab, m);
		if (!enemy)
		{
			std::cerr << "[Spawn] enemy marker " << m.id << " failed: " << m.prefab << std::endl;
			continue;
		}
		// 敵の生存・撃破を監視対象に登録
		WatchEnemy(*enemy);
	}

	// プレイヤー(最初のPlayerマーカーを採用)
	GameObject* player = nullptr;
	for (const auto& m : markers)
	{
		if (m.role != SpawnRole::Player) continue;
		if (player)
		{
			std::cerr << "[Spawn] extra Player marker ignored: " << m.id << std::endl;
			continue;
		}
		player = SpawnAtMarker(*objManager_, m.prefab.empty() ? kDefaultPlayerPrefab : m.prefab, m);
	}

	// マーカーが無い古いマップ用のフォールバック(Prefab既定位置)
	if (!player)
	{
		std::cerr << "[Spawn] no Player marker. using prefab default position" << std::endl;
		PrefabDefinition def;
		if (PrefabFactory::LoadFromFile(kDefaultPlayerPrefab, def))
		{
			player = PrefabFactory::Create(*objManager_, def);
		}
	}

	// カメラ
	CameraFactory cameraFactory;
	cameraFactory.CreateCamera(*objManager_, player);

	// UI
	LoadUI("GameHud");
}

void GameScene::BuildSystems()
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

	attackPrefabs_ = std::make_unique<PrefabCatalog>(CollectPrefabPaths(kAttackPrefabDir));
	prefabSpawner_ = std::make_unique<PrefabSpawner>(*attackPrefabs_, *objManager_);
	attackSpawnService_ = std::make_unique<AttackSpawnService>(*prefabSpawner_, *localBus_);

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

void GameScene::SetupEnvironment()
{
	auto& post = KdShaderManager::Instance().m_postProcessShader;
	auto& ambient = KdShaderManager::Instance().WorkAmbientController();

	// ライト・フォグ
	ambient.SetDirLight(Math::Vector3(-0.45f, -0.75f, 0.48f), Math::Vector3(1.62f, 1.66f, 1.6f));
	ambient.SetDirLightShadowArea(Math::Vector2(100.f, 100.f), 100);
	//ambient.AddPointLight(Math::Vector3(0.2f,0.2f,0.2f), 10.0f, Math::Vector3(0, 5, 0), true);
	ambient.SetFogEnable(false, true);
	ambient.SetheightFog({ 0.7f, 0.7f, 0.7f }, 80.f, -10.f, 100.f);
	ambient.SetAmbientLight(Math::Vector4(0.28f, 0.31f, 0.36f, 1.0f));

	// ポストプロセス
	post.SetFarClippingDistance(50.f);
	post.SetFocusRange(0, 50.0f);
	post.SetExposure(1.05f);
	post.SetContrast(1.25f);
	post.SetSaturation(0.85f);
	post.SetTemperature(-0.3f);
	post.SetTint(-0.15f);

	post.SetMotionBlurEnabled(true);
	post.SetMotionBlurStrength(0.f);
	post.SetMotionBlurMaxLength(0.08f);
	post.SetMotionBlurObjectStrength(1.0f);

	// 画面全体に重ねる質感テクスチャ(約0.15秒ごとに位置を切り替える)
	post.SetSurfaceTexture(KdAssets::Instance().m_textures.GetData("Asset/Textures/Game/p0028_l.png"));
	post.SetSurfaceIntensity(0.6f);
	post.SetSurfaceLumaRange(0.4f, 1.2f);
	post.SetSurfaceTransform({ 2.0f, 2.0f }, { 0, 0 });
	post.SetSurfaceJitter(0.15f);
}

void GameScene::SetupResult()
{
	result_ = std::make_unique<ResultController>();
	resultView_ = std::make_unique<ResultView>();
	resultView_->SetFontNo(kResultFontNo);

	ResultController::Config cfg;
	cfg.lineCount = ResultView::kLineCount;
	result_->SetConfig(cfg);

	result_->onPhaseChanged = [this](ResultController::Phase phase)
		{
			switch (phase)
			{
			case ResultController::Phase::Slow:
				// 撃破の瞬間にスローへ。文字テクスチャもスローの間に作っておく
				Events::PublishHitStop(*localBus_, kResultTimeScale, -1.0f);
				{
					// 操作・視点をロック。コンポーネントはシーンと共に破棄されるので解除は不要
					Events::InputLockChanged lock;
					lock.locked = true;
					GLOBALEVENT->Publish(lock);
				}
				{
					// HUDをフェードアウト(effectが空なら既定のフェード)
					Events::UIScreenRequest hud;
					hud.screen = kHudScreen;
					hud.visible = false;
					hud.duration = kHudFadeOut;
					hud.effect = "";
					localBus_->Publish(hud);
				}
				resultView_->Build(result_->GetPlayTime());
				break;
			case ResultController::Phase::Exit:
				GLOBALEVENT->Publish(Events::SceneChangeRequest(SceneType::Title, true));
				break;
			default:
				break;
			}
		};
}

void GameScene::WatchEnemy(GameObject& enemy)
{
	// 敵ごとのバスを購読する(誰が死んだかをHandleで比べずに済む)
	++aliveEnemies_;
	enemy.GetLocalEventBus().Subscribe<Events::Died>([this](const Events::Died&) { OnEnemyDied(); });
}

void GameScene::OnEnemyDied()
{
	// 配置した敵を全滅させたらボス撃破とみなす
	if (aliveEnemies_ > 0 && --aliveEnemies_ == 0)
	{
		result_->Start();
	}
}

bool GameScene::PollConfirm()
{
	return KdInputManager::Instance().IsPress("Attack");
}