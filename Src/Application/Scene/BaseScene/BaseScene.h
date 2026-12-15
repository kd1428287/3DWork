#pragma once

#include <string>
#include <unordered_map>
#include <vector>
#include "Application/Systems/SystemManager.h"
#include "Application/Definitions/Scene/SceneData.h"

class GameObject;
struct SpawnMarkerDef;
class UIScreenDirector;

class BaseScene
{
public:

	BaseScene();
	virtual ~BaseScene();

	// 生成直後にSceneManagerが1度だけ呼ぶ。共通基盤を作ってからOnEnter()を呼ぶ
	void Enter();

	// 破棄前にSceneManagerが呼ぶ。OnExit()を呼ぶだけで、基盤の破棄はデストラクタに任せる
	void Exit();

	// 全シーン共通の更新処理。
	// systemManager_->Update()を必ず呼ぶ「唯一の入り口」なので、
	// 派生クラスでのオーバーライドは許可しない（呼び忘れを構造的に防ぐため）。
	void Update(float deltaTime);

	void PreDraw(float deltaTime);
	void Draw();
	void DrawSprite();
	void DrawDebug();

	// 読み込んだUI画面の破棄と、要素名での取得(無ければ無効なHandle)
	void UnloadUI(const std::string& screenName);
	Handle<GameObject> FindUI(const std::string& screenName, const std::string& elementName) const;

protected:

	// シーン固有の初期化はこちらに書く(基盤は構築済みの状態で呼ばれる)
	virtual void OnEnter() = 0;

	// シーン固有の終了処理(基盤は生きている)。メンバの手動解放は不要
	virtual void OnExit() {}

	// シーン固有の更新処理はこちらをオーバーライドする
	// (systemManager_->Update()の後に呼ばれる)
	virtual void OnUpdate(float deltaTime) {}

	virtual void OnPreDraw(float deltaTime) {}
	virtual void OnDrawEffects() {}
	virtual void OnDrawBright() {}
	virtual void OnDrawLiquid() {}
	virtual void OnDrawBackground() {}

	// スプライト描画の最後(objManager_のUIより後、Begin/Endの間)に呼ばれる
	virtual void OnDrawSprite() {}

	// UIEditorで作った画面を画面名で読み込む。読み込み済みなら何もしない。visible=falseなら非表示で読み込む
	bool LoadUI(const std::string& screenName, bool visible = true);

	// Asset/Data/Scene/{name}.json を読む。読めなければ全項目が空のまま続行する
	bool LoadSceneData(const std::string& name);

	// 以下はLoadSceneData()の内容を使う。呼ぶ順序(カメラはプレイヤー生成後など)はシーン側で決める
	void ApplyEnvironment();					// 環境を適用する。未指定・読み込み失敗なら既定値で適用
	std::vector<SpawnMarkerDef> BuildMap();	// スカイドームとマップを生成し、スポーンマーカーを返す
	GameObject* CreateCamera(GameObject* target = nullptr);

	// 宣言順の逆に破棄される(派生メンバ → systemManager_ → objManager_ → localBus_)
	std::unique_ptr<EventBus> localBus_ = nullptr;
	std::unique_ptr<ObjectManager> objManager_ = nullptr;
	std::unique_ptr<SystemManager> systemManager_ = nullptr;

	SceneData sceneData_;

private:

	// UI画面の読み込みと表示切り替え。Enter()で生成し、objManager_・localBus_より先に破棄される
	std::unique_ptr<UIScreenDirector> uiDirector_;

	bool entered_ = false;
	bool exited_ = false;
};
