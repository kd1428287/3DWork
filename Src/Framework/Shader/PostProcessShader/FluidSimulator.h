#pragma once

#include <wrl/client.h>

// 読み書きを交互に入れ替えるRTのペア
struct FluidDoubleRT
{
	KdRenderTargetPack	m_rt[2];
	int					m_read = 0;

	void Create(int w, int h, DXGI_FORMAT format)
	{
		m_rt[0].CreateRenderTarget(w, h, false, format);
		m_rt[1].CreateRenderTarget(w, h, false, format);
	}

	void Clear()
	{
		for (KdRenderTargetPack& rt : m_rt) { rt.ClearTexture(kBlackColor); }
	}

	void Release()
	{
		for (KdRenderTargetPack& rt : m_rt) { rt.m_RTTexture.reset(); }
	}

	KdRenderTargetPack& Read() { return m_rt[m_read]; }
	KdRenderTargetPack& Write() { return m_rt[m_read ^ 1]; }
	void Swap() { m_read ^= 1; }
};

// GPU版 Stable Fluids(Jos Stam)。1枚のPSをPassで切り替えて全工程を描く
class FluidSimulator
{
public:
	~FluidSimulator() { Release(); }

	// 床(水面)モードの設定。Initへ渡すと、左端の入口がない、漂う墨になる
	struct FloorSettings
	{
		float worldWidth = 100.0f;	// 格子が覆うワールドの幅(m)
		int   sourceCount = 6;		// 墨の湧き点の数
	};

	// simWidth：格子の幅 / aspect：格子の幅÷高さ(0以下なら画面の縦横比) / floorSettings：nullptrなら画面全体用
	// prewarmSeconds：最初のStep()で先に進めておく時間(秒。0で無効、床モードでは使わない)
	bool Init(int simWidth = 384, float aspect = 0.0f, const FloorSettings* floorSettings = nullptr, float prewarmSeconds = 25.0f);
	void Release();

	// 描画フェーズから毎フレーム1回呼ぶ(GPUへ描画するのでUpdateスレッド側からは呼ばない)
	void Step(float deltaTime);

	// 次のStep()で反映する墨の入力(CPU側の記録のみなのでUpdateから呼んでよい)
	//	posUV/deltaUV … 0〜1の画面座標(Yは下が正)と、このフレームの移動量
	//	radius        … 画面の高さに対する比率
	void AddSplat(const Math::Vector2& posUV, const Math::Vector2& deltaUV, float radius, float density);

	// 濃度を墨と紙の見た目に変換し、現在のレンダーターゲット全体へ描く(背景用)
	void Draw();

	std::shared_ptr<KdTexture> GetDensityTexture() { return m_density.Read().m_RTTexture; }

private:
	// KdFluid_PS.hlslのPASS_*と値を合わせる
	enum class Pass : int
	{
		Advect = 0,
		SplatVelocity,
		SplatDensity,
		Divergence,
		Jacobi,
		Gradient,
		Curl,
		VorticityForce,
		Diffuse,
		Display,
		Coverage,
		EmitDensity,
		Buoyancy,
		Ambient,
	};

	struct Vertex
	{
		Math::Vector3 Pos;
		Math::Vector2 UV;
	};

	struct cbFluid
	{
		Math::Vector2 TexelSize = { 0.0f, 0.0f };	// 1 / シミュレーション解像度
		float DeltaTime = 0.0f;
		float Dissipation = 0.0f;					// 毎秒の減衰率

		float Aspect = 1.0f;						// 幅 / 高さ
		int   Pass = 0;
		float Diffusion = 0.0f;						// 濃度の拡散係数(texel²/秒)
		float Vorticity = 0.0f;						// 渦度強調の強さ(1/秒)

		Math::Vector2 SplatPos = { 0.0f, 0.0f };	// 0〜1の画面座標
		float SplatRadius = 0.05f;					// 画面の高さに対する比率
		float AmbientScale = 1.5f;					// 水流のノイズの格子数(画面の高さあたり)

		Math::Vector3 SplatValue = { 0.0f, 0.0f, 0.0f };	// 速度ならxy、濃度ならx
		float DissipationGain = 0.0f;				// 濃いほど消えやすくする強さ(濃度の移流だけ)

		Math::Vector2 DstSize = { 1.0f, 1.0f };		// 占有率の計測グリッドの解像度
		int   FloorMode = 0;						// 床モードなら1(境界の扱いを切り替える)
		float InletCrop = 0.0f;						// 表示から隠す左端の幅(0〜1)

		float StreamCenterY = 0.4f;			// 入口の中心の高さ(0〜1)
		float StreamHalfWidth = 0.06f;		// 入口の帯の半幅(画面の高さに対する比率)
		float StreamSpeed = 0.0f;			// お手本の流れの速さ(texel/秒)
		int   ClearOutside = 0;				// 移流で領域外から来る値を0にするか(画面全体の濃度)

		float StreamDensity = 0.0f;			// 入口の濃度
		float Gravity = 0.0f;				// 墨が下へ引かれる力(texel/秒²)
		float Time = 0.0f;					// 経過時間(秒)
		float AmbientForce = 0.0f;			// ゆるやかな水流の強さ(texel/秒²)
	};

	struct SplatRequest
	{
		Math::Vector2 Pos;
		Math::Vector2 Delta;
		float Radius = 0.0f;
		float Density = 0.0f;
	};

	// シミュレーションをdt秒進める(パイプラインとサンプラーは設定済みで呼ぶ)
	void Simulate(float dt);

	// fieldをvelocityで移流する(velocity==fieldなら自己移流)。dissipationGainは濃度の移流だけで使う
	void Advect(FluidDoubleRT& velocity, FluidDoubleRT& field, float dissipation, float dissipationGain = 0.0f);

	// 速度場の発散を取り除く(発散 → ヤコビ反復で圧力 → 圧力の勾配を引く)
	void Project();

	// 小さな渦が潰れないよう、渦の回転を強める
	void AddVorticity();

	// fieldを隣のマスとなじませる(墨の滲み)
	void Diffuse(FluidDoubleRT& field);

	// 左端の入口の帯の中を、ストリームの濃度へ近づける
	void Emit(Pass pass, FluidDoubleRT& field);

	// 濃度に比例した力で下へ引く(kGravityが0なら影響なし)
	void AddBuoyancy();

	// 弱い渦状の流れを加え、画面全体用はお手本の流れへ引き寄せる
	void AddAmbientFlow();

	// 入口をノイズで不規則に動かし、濃度と太さにゆらぎを与える(太さの基準は占有率で変える)
	void UpdateStream(float dt);

	// お手本の流れの中心線(x：画面の高さを1とした横位置。KdFluid_PS.hlslのGuideYと合わせる)
	float GuideY(float x) const;

	// 流れの途中にも墨を足して、左右の濃さを均す
	void UpdateMidInk(float dt);

	// 本流の上側へ、小さな飛沫を散らす
	void UpdateSplash(float dt);

	// ときどき、墨を加えない小さな力(水の乱れ)を、ランダムな位置と向きへ加える
	void UpdateDisturbance(float dt);

	// 床モード：ノイズでゆっくり漂い、湧いては薄れる湧き点から、濃度だけを加える
	void UpdateSources(float dt);

	// 墨の占有率を計測する(GPUで縮小してから、数フレーム遅れでCPUへ読み戻す)
	void MeasureCoverage();
	void ReadCoverage();

	// 溜めた入力を速度と濃度へ加える
	void ApplySplats(float dt);

	// fieldの1点(ガウス分布)へvalueを加える
	void Splat(FluidDoubleRT& field, Pass pass, const Math::Vector2& posUV, float radius, const Math::Vector3& value);

	// VS・PS・定数バッファをデバイスへ設定する
	void BindPipeline();

	// src0/src1をt0/t1に渡して、dstへ全画面描画する(srcはnullptr可)
	void DrawPass(Pass pass, KdTexture* src0, KdTexture* src1, KdRenderTargetPack& dst);


	// 描画先は切り替えず、現在のレンダーターゲットへ全画面描画する
	void DrawQuad(Pass pass, KdTexture* src0, KdTexture* src1);

	static constexpr float kMinDeltaTime = 1.0f / 240.0f;
	static constexpr float kMaxDeltaTime = 1.0f / 30.0f;
	static constexpr float kVelocityDissipation = 0.1f;	// 毎秒の減衰率
	static constexpr float kDensityDissipation = 0.035f;
	static constexpr float kDensityDiffusion = 6.0f;	// texel²/秒
	static constexpr float kVorticity = 1.5f;			// 1/秒
	static constexpr float kMaxSplatSpeed = 200.0f;		// texel/秒
	static constexpr int   kMaxSplatSubdivision = 16;
	static constexpr int   kJacobiIterations = 20;
	static constexpr int   kPrewarmFlushInterval = 30;	// 先行計算中にGPUへ命令を送り出す間隔(ステップ)
	static constexpr int   kDensityScale = 3;			// 濃度の格子は速度の何倍の解像度か(画面全体用のみ)

	// 墨の占有率の制御
	static constexpr float kTargetCoverage = 0.25f;	// 画面に占める墨の割合の目標(0〜1)
	static constexpr int   kMeasureInterval = 4;	// 占有率を計測するフレーム間隔
	static constexpr int   kCoverageGridWidth = 32;	// 計測用の縮小グリッドの幅
	static constexpr int   kStagingCount = 3;		// 読み戻し用バッファの数

	// 画面の左端から注がれる墨のストリーム(右端から画面の外へ流れ出る)
	static constexpr float kStreamSpeed = 20.0f;			// お手本の流れの速さ(texel/秒)
	static constexpr float kStreamCenterSwing = 0.08f;		// 入口の中心の上下の振れ幅(画面の高さに対する比率)
	static constexpr float kStreamCenterSpeed = 0.12f;		// 入口の中心が動く速さ(ノイズの変化/秒)
	static constexpr float kStreamDensityMin = 1.0f;		// 入口の濃度の範囲(濃淡のゆらぎ)
	static constexpr float kStreamDensityMax = 1.3f;
	static constexpr float kStreamDensitySpeed = 0.2f;		// 濃度が変わる速さ(ノイズの変化/秒)
	static constexpr float kStreamWidthVar = 0.35f;			// 帯の太さのゆらぎ(基準に対する比率)
	static constexpr float kStreamWidthVarSpeed = 0.35f;	// 太さが変わる速さ(ノイズの変化/秒)
	static constexpr float kStreamWidthMin = 0.15f;			// 帯の半幅の基準の下限(画面の高さに対する比率)
	static constexpr float kStreamWidthMax = 0.35f;			// 上限
	static constexpr float kStreamWidthGain = 0.05f;		// 占有率の不足1あたりの、半幅の基準の変化(比率/秒)
	static constexpr float kStreamWidthMaxRate = 0.02f;		// 半幅の基準の変化速度の上限(比率/秒)
	static constexpr float kCoverageFilterTime = 1.5f;		// 占有率の計測値をなめらかにする時間(秒)
	static constexpr float kCoverageDeadband = 0.01f;		// 目標との差がこの範囲なら、太さの基準を変えない
	// ランダムな力
	static constexpr float kAmbientForce = 8.0f;			// ゆるやかな水流の強さ(texel/秒²)
	static constexpr float kDisturbIntervalMin = 1.5f;		// 小さな乱れが起きる間隔(秒)
	static constexpr float kDisturbIntervalMax = 4.0f;
	static constexpr float kDisturbSpeedMin = 25.0f;		// 乱れの初速(texel/秒)
	static constexpr float kDisturbSpeedMax = 60.0f;
	static constexpr float kDisturbRadiusMin = 0.06f;		// 乱れの大きさ(画面の高さに対する比率)
	static constexpr float kDisturbRadiusMax = 0.12f;

	static constexpr float kGravity = 0.0f;				// 濃度1の墨が下へ引かれる力(texel/秒²)
	static constexpr float kAmbientScale = 1.5f;			// 水流のノイズの格子数(画面の高さあたり。小さいほどゆったり)

	static constexpr float kInletCrop = 0.25f;				// 入口を画面外に置くため、表示しない左端の幅
	static constexpr float kInputDensityScale = 0.4f;		// AddSplatの濃度に掛ける倍率(画面全体用)

	static constexpr float kMaxInputJump = 0.2f;			// 1回の移動量がこれを超える入力は、カーソルの飛びとみなす

	// 途中から発生する墨
	static constexpr int   kMidInkCount = 5;				// 同時に出る数
	static constexpr float kMidInkPeriod = 7.0f;			// 現れて消えるまでの時間(秒)
	static constexpr float kMidInkRate = 1.0f;				// 墨を注ぐ勢い(1/秒)
	static constexpr float kMidInkRadiusMin = 0.035f;		// 大きさ(画面の高さに対する比率)
	static constexpr float kMidInkRadiusMax = 0.07f;
	static constexpr float kMidInkDriftRatio = 0.4f;		// 流れより遅く動かして、尾を引かせる

	// 飛沫
	static constexpr float kSplashInterval = 0.12f;			// 飛沫が出る間隔(秒)
	static constexpr float kSplashRadiusMin = 0.002f;		// 大きさ(画面の高さに対する比率)
	static constexpr float kSplashRadiusMax = 0.006f;
	static constexpr float kSplashDensity = 0.8f;

	// 床(水面)モード。長さはワールドのm
	static constexpr float kFloorVelocityDissipation = 0.8f;	// 速度の毎秒の減衰率
	static constexpr float kFloorVorticity = 3.0f;				// 渦度強調の強さ(1/秒)
	static constexpr float kFloorAmbientSpeed = 1.3f;			// ゆるやかな水流の速さ(m/秒)
	static constexpr float kFloorNoiseCell = 12.0f;			// 水流のノイズ1マスの大きさ(m)
	static constexpr float kFloorDensityDissipation = 0.08f;	// 濃度の毎秒の減衰率
	static constexpr float kFloorDissipationGain = 0.6f;		// 濃いほど消えやすくする強さ(飽和を防ぐ)
	static constexpr float kFloorSourceRadius = 2.5f;			// 湧き点の半径(m)
	static constexpr float kFloorSourceRate = 1.2f;			// 湧き点が墨を注ぐ勢い(1/秒)
	static constexpr float kFloorSourceSwing = 6.0f;			// 湧き点の漂う幅(m)
	static constexpr float kFloorSourceDriftSpeed = 0.05f;		// 湧き点が動く速さ(ノイズの変化/秒)
	static constexpr float kFloorSourcePulseSpeed = 0.1f;		// 湧き具合が変わる速さ(ノイズの変化/秒)

	ID3D11VertexShader*	m_VS = nullptr;
	ID3D11InputLayout*	m_inputLayout = nullptr;
	ID3D11PixelShader*	m_PS = nullptr;

	KdConstantBuffer<cbFluid> m_cb;

	FluidDoubleRT	m_velocity;		// texel/秒(Yは下が正)
	FluidDoubleRT	m_density;		// 墨の濃度(0〜1)
	FluidDoubleRT	m_pressure;		// 圧力(前フレームの値から反復を始める)
	KdRenderTargetPack m_divergence;	// 速度場の発散
	KdRenderTargetPack m_curl;			// 速度場の渦度

	// 占有率の計測：濃度をブロックごとに平均した縮小グリッド → ステージング → CPU
	KdRenderTargetPack m_coverageGrid;
	Microsoft::WRL::ComPtr<ID3D11Texture2D> m_coverageTexture;
	Microsoft::WRL::ComPtr<ID3D11Texture2D> m_staging[kStagingCount];
	int		m_gridWidth = 0;
	int		m_gridHeight = 0;
	int		m_stagingWrite = 0;		// 次にコピーするバッファ
	int		m_stagingRead = 0;		// 次に読み取るバッファ
	int		m_stagingPending = 0;	// コピー済みで未読のバッファ数
	int		m_measureFrame = 0;
	float	m_coverage = 0.0f;		// 最新の計測結果(0〜1)
	bool	m_coverageValid = false;

	std::vector<SplatRequest> m_splats;

	float			m_prewarmSeconds = 0.0f;	// 未実行の先行計算の時間(秒)
	bool			m_prewarming = false;

	float			m_streamTime = 0.0f;
	float			m_streamHalfWidth = 0.08f;	// 占有率に応じて変わる、入口の帯の半幅の基準
	float			m_coverageFiltered = 0.0f;	// なめらかにした占有率
	bool			m_coverageFilterInit = false;
	float			m_disturbTimer = 1.0f;		// 次の乱れまでの残り時間
	int				m_disturbCount = 0;			// 起きた乱れの回数(乱数の種)
	float			m_splashTimer = 0.0f;		// 次の飛沫までの残り時間
	int				m_splashCount = 0;			// 出した飛沫の数(乱数の種)

	int		m_simWidth = 0;
	int		m_simHeight = 0;

	bool			m_floorMode = false;
	FloorSettings	m_floor;
	float			m_worldHeight = 1.0f;		// 格子が覆うワールドの高さ(m)
	float			m_texelsPerMeter = 1.0f;	// 1mあたりの格子数

	Vertex	m_screenVert[4];
};
