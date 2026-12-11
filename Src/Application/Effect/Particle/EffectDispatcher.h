#pragma once

#include <mutex>
#include <atomic>

#include "Framework/Shader/GPUParticle/ParticleBuffer.h"
#include "Application/Definitions/Loaders/EffectDataLoader.h"
#include "EffectInstance.h"
#include "../Common/KdAssetsTextureProvider.h"

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// GPUパーティクルの定義管理・単発発生・描画キュー
// ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== =====
// 発行(イベント購読・寿命・追従)はEffectService + ParticleEffectComponentが担当する。
// ここは次の4つだけを行う。
//   ・JSONから定義を読む(ホットリロードあり)
//   ・単発発生(EmitOneShot)：名前ごとの共有インスタンスへEmitする。オブジェクトは作らない
//   ・インスタンスの貸し出し(Acquire/Return)：追従・継続再生用。プールで使い回す
//   ・描画：共有インスタンスと、コンポーネントがSubmitしたインスタンスをまとめて描く
// 粒子の更新はdeltaTimeそのもの(タイムスケールの影響を受けない)。
//
// 【使い方】
//   dispatcher.Init();                                   // 定義の読み込み
//   dispatcher.Update(dt);                               // 毎フレーム(再ロード + 共有インスタンスの更新)
//   dispatcher.Draw(ParticleDrawPass::Default);          // OnDrawEffects内(コンポーネントのDrawEffectより後)
//   dispatcher.Draw(ParticleDrawPass::Bright);           // OnDrawBright内
//   dispatcher.DrawLiquid();                             // Draw(Default)の直後
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
class EffectDispatcher
{
public:

	EffectDispatcher() {}
	~EffectDispatcher() { Release(); }

	EffectDispatcher(const EffectDispatcher&) = delete;
	EffectDispatcher& operator=(const EffectDispatcher&) = delete;

	bool Init(const std::string& effectDataPath = "Asset/Data/Game/Effect/effectmap.json");

	void Release();

	// 再ロード要求の消化 → 共有インスタンスの更新
	void Update(float deltaTime);

	// 共有インスタンスと、Submit済みのインスタンスをpassで描いて、キューを空にする
	void Draw(ParticleDrawPass pass);

	// 液体表現(BlendMode=LiquidInk)をまとめて描画する(密度描画→ブラー→合成を1回で行う)。
	// Draw(Default)の直後に1フレーム1回呼ぶ。液体が無ければ何もしない
	void DrawLiquid();

	const std::string& GetEffectDataPath() const { return effectDataPath_; }

	// pathと同じJSONを読み込んでいる全EffectDispatcherへ、再ロード要求を立てる(実処理は次回Update())
	static void NotifyDataSaved(const std::string& path);

	// 名前がエフェクト名またはグループ名として定義されているか
	bool HasEffect(const std::string& name) const;

	// 単発発生。名前がグループなら全メンバーを発生させる
	void EmitOneShot(const std::string& name, const Math::Vector3& position, const Math::Vector3& direction);

	// nameがエフェクト名なら1個、グループ名ならメンバー全てのインスタンスを借りる(1つも借りられなければfalse)。
	// 借りたものは、使い終わったらReturnで返す(返さずに破棄してもよいが、プールには戻らない)
	bool Acquire(const std::string& name, std::vector<EffectInstance>& instances, std::vector<std::string>& names);
	void Return(std::vector<EffectInstance>& instances, std::vector<std::string>& names);

	// 借りたインスタンスの描画要求。Draw()/DrawLiquid()までの間、インスタンスを生存させておく事
	void Submit(ParticleDrawPass pass, const EffectInstance& instance);
	void SubmitLiquid(const EffectInstance& instance);

private:

	bool LoadData(const std::string& effectDataPath);
	bool LoadEffectData(const EffectDataFile& data);
	bool LoadGroupsData(const EffectDataFile& data);

	std::unordered_map<std::string, EffectInstance> simpleEffects_;
	std::unordered_map<std::string, std::vector<std::string>> groups_;

	// 使い回し用のインスタンス(エフェクト名ごと)。データ再ロード時に破棄する
	std::unordered_map<std::string, std::vector<EffectInstance>> instancePool_;
	static constexpr size_t kMaxPooledPerEffect = 8;

	std::vector<const EffectInstance*>	drawQueues_[2];	// [0]=Default [1]=Bright
	std::vector<const EffectInstance*>	liquidQueue_;

	KdAssetsTextureProvider textureProvider_;

	std::string effectDataPath_;

	// NotifyDataSaved()が立てるだけの再ロード要求フラグ。実処理はUpdate()冒頭で行う
	std::atomic<bool> reloadRequested_ = false;

	// 生存中の全EffectDispatcherインスタンス(NotifyDataSaved()用)。s_instancesMutexで保護する
	static std::vector<EffectDispatcher*> s_instances;
	static std::mutex s_instancesMutex;
};
