
#pragma once

#include <optional>

#include "../Effect/EffectParams.h"
#include "Application/Core/EventBus/Events/EffectEvents.h"	// EffectId

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// JSON上の1エフェクト定義に対応するデータ
// ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== =====
// EffectEditor(配置・プレビュー編集)とEffectDispatcher(実行時のEmit)の
// 両方が読み込む共通の中間データ。
// ・Name  ：識別名。EffectId名(HitSpark等)と一致させて紐付ける
// ・Params：発生パラメータ(GPUParticleParams)
// ・Pos/Rotate/Scale：エディタでの配置用(実行時の位置はイベント側を使う)
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
struct EffectDefinition
{
	std::string			Name;
	GPUParticleParams	Params;

	
	Math::Vector3	Pos = { 0,0,0 };
	Math::Vector3	Rotate = { 0,0,0 };
	Math::Vector3	Scale = { 1,1,1 };
};

// LiquidInkの質感(全エフェクト共通、JSONの"liquidInk")。
// 既定値はKdPostProcessShader::cbLiquidInfoに合わせている
struct LiquidInkSettings
{
	Math::Vector3	InkColor = { 0.10f, 0.10f, 0.11f };
	Math::Vector3	EdgeColor = { 0.01f, 0.01f, 0.01f };
	float	Threshold = 0.35f;
	float	Softness = 0.05f;
	float	EdgeWidth = 0.15f;
	float	HaloAlpha = 0.25f;
};

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// エフェクト定義JSON全体(1ファイル分)のデータ
// ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== =====
// 単純なエフェクトも方向を受け取るエフェクトも、同じEffects一覧で扱う。
//
// Groups：グループ名 → メンバーのEffect名一覧(名前の参照のみ)。
//	保存順で一時的に参照切れになるので、ロード時には存在チェックをしない
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
struct EffectDataFile
{
	std::vector<EffectDefinition>	Effects;
	std::unordered_map<std::string, std::vector<std::string>>	Groups;

	// 墨の質感(全体設定)。JSONに"liquidInk"が無ければ未設定(反映も保存もしない)
	std::optional<LiquidInkSettings>	LiquidInk;
};

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// エフェクト定義JSONの読み書き専用ラッパー
// ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== =====
// EffectDataFileとJSONの変換だけを担当する。
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
class EffectDataLoader
{
public:

	// pathからエフェクトデータ一式を読み込む。失敗時はfalseを返しoutは変更しない
	static bool Load(const std::string& path, EffectDataFile& out);

	// エフェクトデータ一式をpathへ書き出す
	static bool Save(const std::string& path, const EffectDataFile& data);

	// 墨の質感設定とポストプロセス側の現在値の受け渡し(Save前の取得 / Load後の反映用)
	static LiquidInkSettings CaptureLiquidInk();
	static void ApplyLiquidInk(const LiquidInkSettings& settings);
};
