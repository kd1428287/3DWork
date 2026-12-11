#pragma once

#include "ParticleBuffer.h"	// EmitParameter/ParticleBlendMode等の型を利用するため

//====================================================================
//
// GPUパーティクル用シェーダー
// ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== =====
// ・CS(Init/Emit/Update)とVS/PS一式を保持する。全ParticleBufferインスタンスから
//   共有される(KdShaderManagerが唯一のインスタンスm_particleShaderとして生成する)
// ・Emit/Update用の定数バッファも、呼び出しの都度上書きして使う使い捨てデータのため
//   ここで共有する(KdShaderManagerのcbCamera等と同じ考え方)
// ・パーティクル本体バッファ(StructuredBuffer)自体はParticleBuffer側が個別に持ち、
//   UAV/SRVを引数として渡してくる
//
//====================================================================
class GPUParticleShader
{
public:

	GPUParticleShader() {}
	~GPUParticleShader() { Release(); }

	bool Init();
	void Release();

	// 指定UAVの全要素を「死亡」状態に初期化(ParticleBuffer::Init()から呼ばれる)
	void InitParticles(ID3D11UnorderedAccessView* particleUAV, UINT maxParticleNum);

	// count個ぶん発生させる(startIndex：リングバッファの書き込み開始位置。ParticleBuffer側で管理)
	void Emit(ID3D11UnorderedAccessView* particleUAV,
		UINT maxParticleNum, const ParticleBuffer::EmitParameter& param, UINT count, UINT startIndex);

	// 1フレームぶんのシミュレーション更新
	void Update(ID3D11UnorderedAccessView* particleUAV, UINT maxParticleNum,
		float deltaTime, const Math::Vector3& gravity, const Math::Vector3& followDelta = Math::Vector3::Zero);

	// 描画(ビルボードとしてインスタンシング描画)
	void Draw(ID3D11ShaderResourceView* particleSRV, UINT maxParticleNum,
		const std::shared_ptr<KdTexture>& texture, ParticleBlendMode blendMode,
		const ParticleNoiseParams& noise, const std::shared_ptr<KdTexture>& noiseTexture,
		bool depthTest = true);

private:

	bool CreateShaders();

	bool m_initialized = false;

	//================================================
	// シェーダー
	//================================================
	ID3D11ComputeShader* m_CS_Init = nullptr;
	ID3D11ComputeShader* m_CS_Emit = nullptr;
	ID3D11ComputeShader* m_CS_Update = nullptr;

	ID3D11VertexShader* m_VS = nullptr;
	ID3D11PixelShader* m_PS = nullptr;			// Add用(SV_Target0のみ)
	ID3D11PixelShader* m_PS_Masked = nullptr;	// Alpha用(SV_Target0+カラーグレード除外マスク)

	//================================================
	// 定数バッファ(全ParticleBufferで共有。使い捨てデータのためインスタンス毎に持つ必要がない)
	//================================================
	struct cbInit
	{
		UINT	MaxParticleNum = 0;
		float	_pad[3] = { 0,0,0 };
	};
	KdConstantBuffer<cbInit> m_cb0_Init;

	// ※末尾のEmitSizeEndMin/Maxは元々16バイト境界合わせの_pad[2]だった箇所を転用しており、
	//   構造体全体のサイズ・アライメントは変化していない
	struct cbEmit
	{
		Math::Vector3	EmitPos;
		int				EmitCount = 0;

		Math::Vector3	EmitVelocityMin;
		float			EmitSizeStartMin = 0.0f;

		Math::Vector3	EmitVelocityMax;
		float			EmitSizeStartMax = 0.0f;

		Math::Vector4	EmitColorStartMin = { 2.0f, 2.0f, 1.5f, 1.0f };
		Math::Vector4	EmitColorStartMax = { 2.0f, 2.0f, 1.5f, 1.0f };

		Math::Vector4	EmitColorMin = { 1,1,1,1 };
		Math::Vector4	EmitColorMax = { 1,1,1,1 };

		float			EmitLifeMin = 0.0f;
		float			EmitLifeMax = 0.0f;
		UINT			MaxParticleNum = 0;
		float			RandomSeed = 0.0f;

		float			EmitBillboardMode = 0.0f;
		float			EmitStretchScale = 0.0f;
		float			EmitSizeEndMin = 0.0f;
		float			EmitSizeEndMax = 0.0f;

		// ※必ず末尾に追加する事(途中に挿すとHLSL側とオフセットがズレる。過去に実際発生した事故)
		float			EmitDistribution = 0.0f;	// 0:Directional 1:RadialInPlane 2:Converge
		float			EmitRadialSpeedMin = 0.0f;
		float			EmitRadialSpeedMax = 0.0f;
		float			_padDistribution = 0.0f;

		Math::Vector3	EmitAxis;				// Beam専用：伸びる向き(固定)
		float			_padAxis = 0.0f;		// 16バイト境界合わせ(次に追加するならここを使う)

		float			EmitConvergeRadius = 5.0f;	// 収束開始半径（周囲の広がり具合）
		float			EmitConvergeSpeed = 5.0f;	// 収束速度（または 0指定で 寿命から自動計算）
		UINT			EmitStartIndex = 0;		// リングバッファの書き込み開始位置(HLSL側g_EmitStartIndex)
		float			_padEmit = 0.0f;		// 16バイト境界合わせ

		// 見た目の追加設定(HLSL側g_Emit～と一致させる事)
		float			EmitStretchMaxMul = 6.0f;
		float			EmitFadeIn = 0.0f;
		float			EmitTwinkleAmount = 0.0f;
		float			EmitTwinkleSpeed = 10.0f;
	};
	KdConstantBuffer<cbEmit> m_cb0_Emit;

	struct cbUpdate
	{
		UINT	MaxParticleNum = 0;
		float	DeltaTime = 0.0f;
		float	_pad0[2] = { 0,0 };

		Math::Vector3	Gravity;
		float			_pad1 = 0.0f;

		// ※必ず末尾に追加する事(HLSL側g_FollowDeltaとオフセットを一致させる)
		Math::Vector3	FollowDelta;			// 生きている全粒子への平行移動量
		float			_pad2 = 0.0f;
	};
	KdConstantBuffer<cbUpdate> m_cb0_Update;

	// ノイズ設定(PS用)。Draw()の都度上書きする使い捨てデータ
	// ※HLSL側cbParticleNoise(inc_GPUParticleNoise.hlsli)と一致させる事
	struct cbNoise
	{
		UINT	NoiseFlags = 0;
		float	NoiseScale = 1.0f;
		Math::Vector2	NoiseScroll = { 0, 0 };	// ここまでで16byte

		float	MaskPower = 1.0f;
		float	DissolveStart = 0.5f;
		float	DissolveSoftness = 0.05f;
		float	EdgeWidth = 0.1f;		// 16byte

		Math::Vector4	EdgeColor = { 1, 0.5f, 0.1f, 1 };	// 16byte
	};
	KdConstantBuffer<cbNoise> m_cb_Noise;

	static constexpr UINT kNoiseCBSlot = 4;	// ※他のCBと衝突しない番号に要調整(HLSL側と一致させる)
};
