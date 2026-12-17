#pragma once

#include "Framework/Shader/GPUParticle/GPUParticleShader.h"

// パーティクルの発生方式
//	※GPUParticleLayer::Countの意味がこのモードによって変わる点に注意
//	  (Burst：1回の発生イベントで出す個数／Continuous：1秒あたりに発生させる個数)
enum class ParticleEmitMode
{
	Burst,		// 各LayerのCount個を一度に発生。EmitInterval(秒)ごとに繰り返す(0以下なら再生開始時の1回のみ)
	Continuous,	// 各LayerのCount個/秒のペースで、再生中ずっと発生させ続ける
};

// パーティクルをどの描画パスから描画するか(ビットフラグ)
//	DrawLit(通常)とDrawBloom(発光)の両方からDraw()が呼ばれ、フラグに含まれるパスだけ描画する。
//	両方に出せるようにビットフラグにしている
enum class ParticleDrawPass : uint8_t
{
	Default = 1 << 0,	// 通常の合成(DrawLitから描画される)
	Bright = 1 << 1,	// ブルームポストシェーダーの入力として描画され、発光して見える(DrawBrightから描画される)
};

inline ParticleDrawPass operator|(ParticleDrawPass a, ParticleDrawPass b)
{
	using T = std::underlying_type_t<ParticleDrawPass>;
	return static_cast<ParticleDrawPass>(static_cast<T>(a) | static_cast<T>(b));
}
inline ParticleDrawPass operator&(ParticleDrawPass a, ParticleDrawPass b)
{
	using T = std::underlying_type_t<ParticleDrawPass>;
	return static_cast<ParticleDrawPass>(static_cast<T>(a) & static_cast<T>(b));
}
inline ParticleDrawPass& operator|=(ParticleDrawPass& a, ParticleDrawPass b)
{
	a = a | b;
	return a;
}

// flagsにtestのビットが1つでも立っていればtrue
//	(testに単一のパス値を渡す使い方を想定。EffectInstance::Draw(pass)の判定に使う)
inline bool KdHasDrawPassFlag(ParticleDrawPass flags, ParticleDrawPass test)
{
	using T = std::underlying_type_t<ParticleDrawPass>;
	return (static_cast<T>(flags) & static_cast<T>(test)) != 0;
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 発生方向(baseDir)を軸にした「1層分」の速度分布の形状定義
// ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== =====
// VelocityMin = baseDir * DirScaleMin - OffsetMin
// VelocityMax = baseDir * DirScaleMax + OffsetMax
// 見た目(サイズ・寿命・色)はParticleAppearanceで扱う
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
struct DirectionalEmitShape
{
	// Directional(既定)：baseDir軸のDirScale/Offsetで速度範囲(箱型)を決める。
	// RadialInPlane：水平面内のランダムな角度へ均等に飛ばす(角度はGPU側で毎粒子決定)。
	//	十字/放射状に広がるヒットスパーク向け。DirScale/Offsetはこのモードでは使わない
	// Converge：周囲(半径ConvergeRadiusの球面)から発生位置(中心)へ集まる。チャージ演出向け
	ParticleEmitDistribution Distribution = ParticleEmitDistribution::Directional;

	// ---- Directional用 ----
	float	DirScaleMin = 1.0f;
	float	DirScaleMax = 4.0f;
	Math::Vector3	OffsetMin = { 1.0f, 0.5f, 1.0f };
	Math::Vector3	OffsetMax = { 1.0f, 1.5f, 1.0f };

	// ---- RadialInPlane用：速度の大きさの範囲のみ指定(角度はGPU側の乱数任せ) ----
	float	RadialSpeedMin = 1.0f;
	float	RadialSpeedMax = 4.0f;

	// ---- Converge用：収束開始半径と速度(Speed<=0なら寿命ぴったりで中心へ到達) ----
	float	ConvergeRadius = 5.0f;
	float	ConvergeSpeed = 0.0f;

	// Position/VelocityMin/VelocityMax(またはDistribution/RadialSpeed)のみを埋めて返す。
	// 他フィールドは既定値のまま(Size/Life/Color/BillboardModeはGPUParticleLayer側で上書きされる)
	ParticleBuffer::EmitParameter ToEmitParameter(const Math::Vector3& worldPos, const Math::Vector3& baseDir) const;
};

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// パーティクルの見た目の時間変化(発生時→消滅時)。Shapeの種類に依らず共通で使い回す
// ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== =====
// Size/ColorはStart→Endを寿命で線形補間する(VS側)。
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
struct ParticleAppearance
{
	float	LifeMin = 0.45f;
	float	LifeMax = 0.8f;

	// 発生時サイズの範囲
	float	SizeStartMin = 0.02f;
	float	SizeStartMax = 0.06f;
	// 消滅時サイズの範囲(既定値はStartと同じ＝サイズ変化なし)
	float	SizeEndMin = 0.02f;
	float	SizeEndMax = 0.06f;

	Math::Vector4	ColorStartMin = { 0.1f, 0.1f, 0.1f, 1.0f };
	Math::Vector4	ColorStartMax = { 0.1f, 0.1f, 0.1f, 1.0f };

	Math::Vector4	ColorMin = { 0.1f, 0.85f, 0.4f, 1.0f };
	Math::Vector4	ColorMax = { 0.1f, 0.85f, 0.4f, 1.0f };

	// 発生直後のフェードイン時間(寿命比0～1。0で無効)
	float	FadeIn = 0.0f;

	// きらめき(粒ごとの位相で明るさを揺らす)。Amountは0～1で0なら無効、Speedは速さ
	float	TwinkleAmount = 0.0f;
	float	TwinkleSpeed = 10.0f;

	// pのLife/Size/Colorぶんだけを上書きする(Position/Velocity/BillboardMode等はそのまま維持)
	void ApplyTo(ParticleBuffer::EmitParameter& p) const;
};

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 汎用エフェクトの1層分(発生形状 + 見た目 + そのレイヤーのEmit数 + ビルボード方式)
//	Count の意味はGPUParticleParams::EmitModeに従う
//	(Burst：1回の発生イベントで出す個数／Continuous：1秒あたりに発生させる個数)
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
struct GPUParticleLayer
{
	DirectionalEmitShape	Shape;
	ParticleAppearance		Appearance;
	int		Count = 30;

	// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
	// ストレッチビルボード関連
	//	Stretchなら速度方向に伸びる(計算はKdGPUParticle_VS.hlsl)。
	//	長さの上限倍率はStretchMaxMul
	// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
	ParticleBillboardMode	BillboardMode = ParticleBillboardMode::Normal;
	float					StretchScale = 0.15f;

	// Stretchの長さの上限(sizeに対する倍率)。細く長い筋にしたい時は大きくする
	float					StretchMaxMul = 6.0f;

	// Shape(速度)にAppearance(見た目)とBillboardMode/StretchScaleを合成して返す。
	// EffectInstance側は基本的にlayer.Shape.ToEmitParameter()ではなくこちらを呼ぶこと
	ParticleBuffer::EmitParameter ToEmitParameter(const Math::Vector3& worldPos, const Math::Vector3& baseDir) const;
};

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 1エフェクト分のパーティクル発生パラメータ(1層以上のLayersで構成)
// ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== =====
// baseDirが{0,0,0}ならOffset範囲の等方分布になる。
// 方向を使う場合は呼び出し側がイベントごとに渡す。
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
struct GPUParticleParams
{
	UINT	MaxParticleNum = 500;	// KdGPUParticle::Init()に渡す同時最大パーティクル数

	ParticleEmitMode	EmitMode = ParticleEmitMode::Burst;
	float	EmitInterval = 0.0f;	// Burst：再発生までの間隔(秒)。0以下なら自動リピートしない

	std::vector<GPUParticleLayer>	Layers = { GPUParticleLayer{} };	// 最低1層

	Math::Vector3	Gravity = { 0.0f, -0.5f, 0.0f };

	std::string	TexturePath;	// Asset/Textureからの相対パス

	// ノイズ(マスク/ディゾルブ)。Noise.flagsが0、またはNoiseTexturePathが空なら無効
	ParticleNoiseParams	Noise;
	std::string	NoiseTexturePath;	// Asset/Textureからの相対パス(タイリング可能なもの。Rチャンネルを使用)

	ParticleBlendMode BlendMode = ParticleBlendMode::Add;	// KdGPUParticle::Draw()へそのまま渡され、実際に切り替わる

	// どの描画パス(DrawLit/DrawBloom)から描画されるか(ビットフラグ、複数同時可)。
	// デフォルトはLitのみ
	ParticleDrawPass DrawPassFlags = ParticleDrawPass::Default;

	// falseならZテストを無効にし、手前の物に隠されず常に描画する
	bool DepthTest = true;

	// Converge層の発生を収束時間のこの割合(0〜1)に散らす。収束時刻は同じ。
	// EffectFollowSpawnで時間指定した場合のみ(呼び出し側の指定が優先)
	float SpawnSpread = 0.0f;

	// 継続・リピート再生の最大再生時間(秒)。過ぎたら自動でStopする。0以下なら無期限(Detach漏れの保険)
	float MaxDuration = 0.0f;

	// Continuous、またはBurstでEmitInterval>0の場合はtrue(=再生中はStop()が必要になる)
	bool IsLooping() const;
};
