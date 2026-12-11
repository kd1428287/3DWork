#pragma once

#include <atomic>
#include <mutex>
#include <unordered_map>

#include "ShapeEffectInstance.h"
#include "../Common/KdAssetsTextureProvider.h"

// エフェクト名に対応する定義(素材+複数パーツ)
struct ShapeEffectDefinition
{
	ShapeEffectParams		Params;
	std::vector<ShapePart>	Parts;
};

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 一枚テクスチャエフェクトの定義管理と描画キュー
// ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== =====
// インスタンスの寿命・更新・位置はShapeEffectComponent(GameObject)が持つ。
// ここは「定義からインスタンスを作る」「描画要求を溜めて奥から順に描く」だけを行う。
//
// 【使い方】
//   dispatcher.Init();
//   dispatcher.Build("Name", instance);                       // コンポーネントのAwakeで
//   dispatcher.Submit(pass, instance, base, scale);           // コンポーネントのDrawEffect/DrawBrightで
//   dispatcher.Flush(pass);                                   // シーンのOnDrawEffects/OnDrawBrightで
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
class ShapeEffectDispatcher
{
public:

	ShapeEffectDispatcher() {}
	~ShapeEffectDispatcher() { Release(); }

	ShapeEffectDispatcher(const ShapeEffectDispatcher&) = delete;
	ShapeEffectDispatcher& operator=(const ShapeEffectDispatcher&) = delete;

	// dataPathのJSONから定義を読み込む(無い・壊れている場合も、コードからのRegisterDefinitionだけで動ける)
	bool Init(const std::string& dataPath = "Asset/Data/Game/Effect/shapeeffectmap.json");
	void Release();

	// 名前の定義を登録する(同名は上書き)
	void RegisterDefinition(const std::string& name, const ShapeEffectDefinition& def);

	// pathと同じJSONを読み込んでいる全ShapeEffectDispatcherへ、再ロード要求を立てる(実処理は次回Build())
	static void NotifyDataSaved(const std::string& path);

	bool HasDefinition(const std::string& name) const { return definitions_.find(name) != definitions_.end(); }

	// 定義からインスタンスを初期化する。名前が無ければfalse
	bool Build(const std::string& name, ShapeEffectInstance& out);

	// 描画要求を積む。instanceはFlush()までの間、生存させておく事
	void Submit(ParticleDrawPass pass, const ShapeEffectInstance& instance, const Math::Matrix& base, float scale);

	// 積んだ要求をカメラから遠い順に描いて空にする
	void Flush(ParticleDrawPass pass);

private:

	// JSONの定義を読み込んで登録する(同名は上書き。JSONから消えた定義は残る)
	bool LoadData(const std::string& path);

	struct Submitted
	{
		const ShapeEffectInstance*	instance = nullptr;
		Math::Matrix				base;
		float						scale = 1.0f;
		float						distSq = 0.0f;
	};

	std::unordered_map<std::string, ShapeEffectDefinition>	definitions_;
	std::vector<Submitted>	queues_[2];	// [0]=Default [1]=Bright

	KdAssetsTextureProvider	textureProvider_;

	std::string				dataPath_;
	std::atomic<bool>		reloadRequested_ = false;

	// 生存中の全インスタンス(NotifyDataSaved()用)
	static std::vector<ShapeEffectDispatcher*>	s_instances;
	static std::mutex							s_instancesMutex;
};
