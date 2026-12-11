#pragma once

//====================================================================
//
// GPUパーティクル用バッファ
// ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== =====
// ・パーティクルデータ本体(StructuredBuffer)はインスタンスごとにここで保持する
// ・発生(Emit)／更新(Update)／描画(Draw)の実処理はGPUParticleShader(全インスタンスで
//   共有。KdShaderManager::Instance().particleShader_が唯一のインスタンス)に委譲する
//
// 【使い方】
//   ParticleBuffer particle;
//   particle.Init(10000);
//   :
//   // 毎フレーム
//   particle.Emit(emitParam, 50);      // 発生させたい時だけ呼ぶ
//   particle.Update(deltaTime);        // シミュレーション更新
//   particle.Draw(pTexture);           // 描画(3D描画パスの最後、半透明描画のタイミングで)
//
//====================================================================

// パーティクルのビルボード方式
enum class ParticleBillboardMode
{
	Normal,		// カメラ正面を向く正方形のビルボード(従来通り)
	Stretch,	// 速度方向へ伸びる板ポリ(火花・斬撃の軌跡等、速く飛ぶ表現向け)
	Beam,		// 静止したまま、固定した軸(Particle::Axis)方向へ中心から両端に伸びる板ポリ(線エフェクト向け)
};

// 初速の決め方(Layer単位)
enum class ParticleEmitDistribution
{
	Directional,	// 従来通り：baseDir軸のVelocityMin〜Maxの範囲(箱型の乱数)で決める
	RadialInPlane,	// 水平面(XZ)内でランダムな角度へ均等に飛ばす
	Converge,		// 周囲から中心点(param.Position)へ集まる（球状・円盤状）
};

// パーティクルのブレンドモード
//	ParticleBuffer::Draw()の引数として渡し、GPUParticleShader側でKdBlendStateへ変換する
enum class ParticleBlendMode
{
	Add,	// 加算合成(発光系の火花・炎向け)
	Alpha,	// 半透明合成(煙・砂煙等、加算だと不自然になるもの向け)
	Multiply,
	LiquidInk,	// 墨の液体表現用：密度として描画し、ポストプロセス側でブラー+しきい値合成する(EffectDispatcher::DrawLiquid()で描画)
};

// ノイズ(マスク/ディゾルブ)の機能フラグ
enum ParticleNoiseFlag : UINT
{
	ParticleNoiseFlag_Mask     = 1 << 0,	// ノイズでアルファ形状を崩す
	ParticleNoiseFlag_Dissolve = 1 << 1,	// 寿命に応じてノイズ順に消す
};

// ノイズ設定(エミッタ単位。1回のDraw()で全粒子に共通して適用される)
//	※GPUParticleShader::cbNoise(HLSL側cbParticleNoise)へ転送される
struct ParticleNoiseParams
{
	UINT	flags = 0;			// 0ならノイズ無効
	float	noiseScale = 1.0f;		// ノイズUVのタイリング倍率
	Math::Vector2	scroll = { 0, 0 };	// 寿命の間に動くUV量

	float	maskPower = 1.0f;		// マスクのコントラスト

	float	dissolveStart = 0.5f;		// ディゾルブ開始の寿命比(0〜1)
	float	dissolveSoftness = 0.05f;	// 境界のなめらかさ
	float	edgeWidth = 0.1f;		// エッジ発光帯の幅
	Math::Vector4	edgeColor = { 1.0f, 0.5f, 0.1f, 1.0f };	// a=発光強度
};

class ParticleBuffer
{
public:

	ParticleBuffer() {}
	~ParticleBuffer() { Release(); }

	// パーティクル1粒のデータ
	// ※HLSL側(inc_KdGPUParticle.hlsli の Particle構造体)とレイアウトを必ず一致させる事
	// ※SizeStart/SizeEndはColorStart/Colorと同様、寿命に応じてVS側で線形補間される想定
	struct Particle
	{
		Math::Vector3	Position;
		float			Life = 0.0f;

		Math::Vector3	Velocity;
		float			SizeStart = 0.1f;		// 発生時サイズ(旧Size)

		Math::Vector4	ColorStart = { 0.f,0.f,0.f, 1.0f };	// 発生直後の熱い色(1.0超で明るめに)
		Math::Vector4	Color = { 0.f,0.f,0.f, 1.0f };						// 冷えた後の最終色

		float			LifeMax = 1.0f;

		float			BillboardMode = 0.0f;	// ParticleBillboardMode::Normal相当
		float			StretchScale = 0.0f;	// Stretch時のみ使用：速度→伸び量の係数。Beam時は「幅」として読み替える
		float			SizeEnd = 0.0f;			// 消滅時サイズ(旧_pad を転用)

		Math::Vector3	Axis = { 0,0,1 };		// Beam専用：伸びる向き(固定。速度とは無関係)
		float			Distribution = 0.0f;	// 0: Directional, 1: RadialInPlane, 2: Converge
		Math::Vector3	ConvergeCenter = { 0.f,0.f,0.f };
		float			_pad = 0;

		// 見た目の追加設定(Layer単位。必ず末尾に追加する事)
		float			StretchMaxMul = 6.0f;	// Stretch時の長さの上限(sizeに対する倍率)
		float			FadeIn = 0.0f;			// 発生直後のフェードイン時間(寿命比。0で無効)
		float			TwinkleAmount = 0.0f;	// きらめきの深さ(0～1。0で無効)
		float			TwinkleSpeed = 10.0f;	// きらめきの速さ
	};

	// 発生パラメータ
	struct EmitParameter
	{
		Math::Vector3	Position;

		Math::Vector3	VelocityMin = { -1,-1,-1 };
		Math::Vector3	VelocityMax = { 1, 1, 1 };

		float			SizeStartMin = 0.1f;
		float			SizeStartMax = 0.3f;
		float			SizeEndMin = 0.1f;
		float			SizeEndMax = 0.3f;

		float			LifeMin = 0.5f;
		float			LifeMax = 1.5f;

		Math::Vector4	ColorStartMin = { 2.0f, 2.0f, 1.5f, 1.0f };
		Math::Vector4	ColorStartMax = { 2.0f, 2.0f, 1.5f, 1.0f };

		Math::Vector4	ColorMin = { 0.f, 0.f, 0.f, 1.0f };
		Math::Vector4	ColorMax = { 0.f, 0.f, 0.f, 1.0f };

		ParticleBillboardMode	BillboardMode = ParticleBillboardMode::Normal;
		float					StretchScale = 0.0f;

		ParticleEmitDistribution	Distribution = ParticleEmitDistribution::Directional;
		float						RadialSpeedMin = 1.0f;	// RadialInPlane専用：速度の大きさの範囲(最小)
		float						RadialSpeedMax = 4.0f;	// RadialInPlane専用：速度の大きさの範囲(最大)

		Math::Vector3	Axis = { 0,0,1 };	// Beam専用：伸びる向き(固定。baseDirをそのまま渡す想定)
	
		float			ConvergeRadius = 5.0f;	// 収束開始半径（周囲の広がり具合）
		float			ConvergeSpeed = 5.0f;	// 収束速度（または 0指定で 寿命から自動計算）

		// 見た目の追加設定(Layer単位)
		float			StretchMaxMul = 6.0f;	// Stretch時の長さの上限(sizeに対する倍率)
		float			FadeIn = 0.0f;			// 発生直後のフェードイン時間(寿命比。0で無効)
		float			TwinkleAmount = 0.0f;	// きらめきの深さ(0～1。0で無効)
		float			TwinkleSpeed = 10.0f;	// きらめきの速さ
	};

	//================================================
	// 初期化・解放
	//================================================

	// maxParticleNum：同時に存在できる最大パーティクル数
	bool Init(UINT maxParticleNum = 10000);

	void Release();

	//================================================
	// 更新・描画
	//================================================

	// パーティクルをcount個発生させる(リングバッファへ書き込み)
	void Emit(const EmitParameter& param, UINT count);

	// 1フレームぶんのシミュレーション更新(コンピュートシェーダーで実行)
	// followDelta：生きている全粒子をこのフレームだけ平行移動する量(発生源へ追従させる用)
	void Update(float deltaTime, const Math::Vector3& gravity = { 0.0f, -0.5f, 0.0f }, const Math::Vector3& followDelta = Math::Vector3::Zero);

	// 全粒子を即座に死亡状態へ戻す(再利用前の後始末用)
	void Clear();

	// 全粒子が既に死亡している時だけ呼ぶ：書き込み位置を先頭へ戻し、更新・描画の対象数を0へ戻す
	void Rewind();

	// 描画(ビルボードとして描画)
	// ※事前にKdShaderManager::WriteCBCamera等でカメラ情報の転送が済んでいる事
	// noise.flagsが0、またはnoiseTextureが無い場合はノイズなしで描画する
	void Draw(const std::shared_ptr<KdTexture>& texture, ParticleBlendMode blendMode = ParticleBlendMode::Add,
		const ParticleNoiseParams& noise = ParticleNoiseParams{}, const std::shared_ptr<KdTexture>& noiseTexture = nullptr,
		bool depthTest = true);

	UINT GetMaxParticleNum() const { return maxParticleNum_; }

private:

	bool CreateBuffers(UINT maxParticleNum);

	bool initialized_ = false;

	UINT maxParticleNum_ = 0;

	//================================================
	// バッファ
	//================================================

	// パーティクル本体(CS：UAVで読み書き／VS：SRVで読み取り)
	ID3D11Buffer* particleBuffer_ = nullptr;
	ID3D11UnorderedAccessView* particleUAV_ = nullptr;
	ID3D11ShaderResourceView* particleSRV_ = nullptr;

	// 発生用リングバッファの書き込みカーソル(CPU側で管理し、Emit時にCSへ渡す)
	UINT emitCursor_ = 0;

	// 更新・描画の対象数(リングバッファの先頭からこの数だけが生きうる)。発生のたびに増え、最大数で頭打ち
	UINT drawCount_ = 0;
};
