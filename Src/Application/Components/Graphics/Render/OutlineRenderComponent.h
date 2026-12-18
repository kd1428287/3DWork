#pragma once
#include "../../Tags/IModelRenderSource.h"
#include "../../Tags/IRenderable.h"
#include "Mod/DissolveComponent.h"

// Prefab/JSONから受け取る設定(paramsのキー名はメンバ名と同じ)
struct OutlineConfig
{
	float width = 0.02f;	// 輪郭線の太さ(ワールド単位)
};

// ============================================================
// 同一GameObjectのモデル(IModelRenderSource)を、裏面拡大法の輪郭線として
// もう1回描画する。ModelRenderComponentとは独立して動くため、付けた
// オブジェクトだけがコストを払う。墨色への変換はPS_Lit側で行う。
// 同じGameObjectにDissolveComponentがあれば、本体と同じ閾値で輪郭線も削れる
// (縁の発光は輪郭線には載せない。完全に消えたら描画しない)。
// ============================================================
class OutlineRenderComponent : public ComponentBase, public IRenderable
{
public:
	using Config = OutlineConfig;

	explicit OutlineRenderComponent(GameObject* owner);

	void Awake() override;

	void SetConfig(const Config& config) { width_ = config.width; }

	// 陰影ありパスで、ステンシルでシルエット内を除外した輪郭描画を行う
	void DrawLit() override;

private:
	TransformComponent* transform_ = nullptr;
	IModelRenderSource* modelSource_ = nullptr;
	DissolveComponent* dissolve_ = nullptr;	// 無ければnullptr(通常描画)

	float width_ = 0.02f;

	UINT stencilRef_ = 1;	// 個体ごとのステンシル値(1〜255)
};
