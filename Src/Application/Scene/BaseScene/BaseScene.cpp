#include "BaseScene.h"
#include "Application/main.h"
#include "Application/Editor/Tools/MapEditor.h"
#include "UIScreenDirector.h"
#include "EnvironmentApplier.h"
#include "Application/Definitions/Loaders/JsonLoader.h"
#include "Application/Definitions/Loaders/MapLoader.h"
#include "Application/Definitions/Scene/EnvironmentDataJson.h"
#include "Application/Definitions/Scene/SceneDataJson.h"
#include "Application/Factories/Common/CameraFactory.h"
#include "Application/Factories/GamePlay/Map/TerrainFactory.h"

namespace
{
	constexpr const char* kSceneDataDir = "Asset/Data/Scene/";
}

BaseScene::BaseScene() = default;
BaseScene::~BaseScene() = default;

void BaseScene::Enter()
{
	if (entered_) return;
	entered_ = true;

	localBus_ = std::make_unique<EventBus>();
	objManager_ = std::make_unique<ObjectManager>(localBus_.get());
	systemManager_ = std::make_unique<SystemManager>();
	uiDirector_ = std::make_unique<UIScreenDirector>(*objManager_, *localBus_);

	// 最低限保証しておく(派生のOnEnter()で再設定されることがある)
	systemManager_->SetExecutionOrder(
		[this](float dt) { objManager_->PreUpdate(dt); },
		[this](float dt) { objManager_->Update(dt); },
		[this](float dt) { objManager_->PostUpdate(dt); }
	);

	OnEnter();
}

void BaseScene::Exit()
{
	if (!entered_ || exited_) return;
	exited_ = true;

	// 基盤はここでは壊さない(デストラクタが派生メンバ → 基底メンバの順で破棄する)
	OnExit();
}

void BaseScene::Update(float deltaTime)
{
	// 各シーンで登録された実行順の通りに、システムをまとめて更新する
	systemManager_->Update(deltaTime);

	// UI画面の表示切り替えは生の経過時間で進める(停止やヒットストップの影響を受けない)
	uiDirector_->Update(deltaTime);

	// シーン固有の処理は派生クラスのOnUpdate()に任せる
	OnUpdate(deltaTime);
}

// 描画前処理
void BaseScene::PreDraw(float deltaTime)
{
	objManager_->PreDraw();

	OnPreDraw(deltaTime);
}

void BaseScene::Draw()
{
	// ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== =====
	// 光を遮るオブジェクト(影を生み出す要因となるオブジェクト)をBeginとEndの間にまとめてDrawする
	KdShaderManager::Instance().m_StandardShader.BeginGenerateDepthMapFromLight();
	{
		objManager_->GenerateDepthMapFromLight();
	}
	KdShaderManager::Instance().m_StandardShader.EndGenerateDepthMapFromLight();

	// ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== =====
	// 影の中でも描画される影を書きたいオブジェクトをBeginとEndの間にまとめてDrawする
	KdShaderManager::Instance().m_StandardShader.BeginGenerateCharaDepthMapFromLight();
	{
		objManager_->DrawCharaShadow();
	}
	KdShaderManager::Instance().m_StandardShader.EndGenerateCharaDepthMapFromLight();


	// ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== =====
	// 陰影のないオブジェクト(背景など)はBeginとEndの間にまとめてDrawする
	KdShaderManager::Instance().m_StandardShader.BeginUnLit();
	{
		objManager_->DrawUnLit();
	}
	KdShaderManager::Instance().m_StandardShader.EndUnLit();

	// ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== =====
	// 陰影のあるオブジェクト(光源の影響を受けるオブジェクト)はBeginとEndの間にまとめてDrawする
	KdShaderManager::Instance().m_StandardShader.BeginLit();
	{
		objManager_->DrawLit();
	}
	KdShaderManager::Instance().m_StandardShader.EndLit();

	// ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== =====
	// 陰影のないオブジェクト(エフェクトなど)はBeginとEndの間にまとめてDrawする
	KdShaderManager::Instance().m_StandardShader.BeginUnLit();
	{
		objManager_->DrawEffect();
		OnDrawEffects();
	}
	KdShaderManager::Instance().m_StandardShader.EndUnLit();

	// ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== =====
	// 光源オブジェクト(自ら光るオブジェクトやエフェクト)はBeginとEndの間にまとめてDrawする
	//KdShaderManager::Instance().m_postProcessShader.BeginBright();
	//{
	//	//objManager_->DrawBright();
	//	//OnDrawBright();
	//}
	//KdShaderManager::Instance().m_postProcessShader.EndBright();
}

void BaseScene::DrawSprite()
{
	// 画面全体の背景は、スプライトより先に描く
	OnDrawBackground();

	// ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== =====
	// 2Dの描画はこの間で行う
	KdShaderManager::Instance().m_spriteShader.Begin();
	{
		objManager_->DrawSprite();

		KdShaderManager::Instance().m_spriteShader.SetMatrix(Math::Matrix::Identity);

		// リザルトUIなどのカスタムスプライト描画
		OnDrawSprite();
	}
	KdShaderManager::Instance().m_spriteShader.End();
}

void BaseScene::DrawDebug()
{
	// ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== =====
	// デバッグ情報の描画はこの間で行う
	KdShaderManager::Instance().m_StandardShader.BeginUnLit();
	{
		objManager_->DrawDebug();
	}
	KdShaderManager::Instance().m_StandardShader.EndUnLit();
}

bool BaseScene::LoadUI(const std::string& screenName, bool visible)
{
	// Enter()前はuiDirector_が無いので読み込めない
	return uiDirector_ && uiDirector_->Load(screenName, visible);
}

void BaseScene::UnloadUI(const std::string& screenName)
{
	if (uiDirector_) uiDirector_->Unload(screenName);
}

Handle<GameObject> BaseScene::FindUI(const std::string& screenName, const std::string& elementName) const
{
	return uiDirector_ ? uiDirector_->Find(screenName, elementName) : Handle<GameObject>{};
}

bool BaseScene::LoadSceneData(const std::string& name)
{
	return JsonLoader::LoadAs(std::string(kSceneDataDir) + name + ".json", sceneData_);
}

void BaseScene::ApplyEnvironment()
{
	// 未指定や読み込み失敗のときは、既定値のまま適用する
	EnvironmentData env;
	if (!sceneData_.environment.empty()) { JsonLoader::LoadAs(sceneData_.environment, env); }
	EnvironmentApplier::Apply(env);
}

std::vector<SpawnMarkerDef> BaseScene::BuildMap()
{
	TerrainFactory terrainFactory;
	terrainFactory.CreateSkydome(*objManager_, 0);

	std::vector<SpawnMarkerDef> markers;
	if (!sceneData_.map.empty())
	{
		MapLoader loader;
		loader.LoadMapFromJson(sceneData_.map, *objManager_, terrainFactory, &markers);
	}
	return markers;
}

GameObject* BaseScene::CreateCamera(GameObject* target)
{
	CameraFactory cameraFactory;
	CameraRigConfig config;
	config.profilePath = sceneData_.camera;
	return cameraFactory.CreateCamera(*objManager_, config);
}
