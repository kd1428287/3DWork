#pragma once
#include <unordered_map>
//============================================================
//
// 基本シェーダー
//
//============================================================
// 墨変換のプリセット名(JSONからは名前で指定する。増やす時はFromPresetとJSON側のenum表も更新)
enum class KdInkPreset
{
	None,		// 変換なし
	Bright,		// 白主体(環境)
	Dark,		// 黒主体(敵)
};

// 墨の濃淡変換の設定(Amount=0なら従来の描画)。HLSL側cbObjectの並びと一致させること
struct KdInkStyle
{
	Math::Vector3	Black = { 0.02f, 0.02f, 0.025f };	// 最暗の墨色
	float			Amount = 0.0f;						// 0=変換なし 1=完全に墨

	Math::Vector3	Paper = { 2.5f, 2.4f, 2.2f };		// 最明の紙色(ACES後に白へ近づく値)
	float			Bias = 1.0f;						// 1未満で白寄り、1超で黒寄り

	float			Contrast = 1.0f;
	float			Steps = 0.0f;						// 濃淡の段数(0で連続)
	float			LumaScale = 1.0f;					// 変換前の輝度補正(Lambertが1/πのため3前後から)
	float			NoiseAmount = 0.0f;					// 濃淡ゆらぎの強さ(0で無効。白寄りの面ほど効く)

	float			NoiseScale = 0.5f;					// ゆらぎの細かさ(ワールド座標への倍率)
	float			_blank[3] = { 0.0f, 0.0f, 0.0f };

	// 白主体(環境オブジェクト用)
	static KdInkStyle Bright() { KdInkStyle s; s.Amount = 0.65f; s.Bias = 0.75f; s.Contrast = 1.2f; s.Steps = 0.0f; s.NoiseAmount = 0.35f; return s; }
	// 黒主体(敵用)
	static KdInkStyle Dark() { KdInkStyle s; s.Amount = 0.65f; s.Bias = 1.3f; s.Contrast = 1.5f; s.Steps = 2.0f; return s; }

	// プリセット名から設定を作る(Noneは変換なし)
	static KdInkStyle FromPreset(KdInkPreset preset)
	{
		switch (preset)
		{
		case KdInkPreset::Bright: return Bright();
		case KdInkPreset::Dark: return Dark();
		default: return KdInkStyle();
		}
	}
};

// オーラの見た目の種類(HLSL側g_AuraKindの値と一致させること)
enum class KdAuraKind
{
	Rim,	// 輪郭が光るリムライト型
	Flame,	// 輪郭に沿って立ち上る炎型
	Ink,
};

// オーラの設定(Intensity=0なら実質描画されない)。HLSL側cbObjectの並びと一致させること
// ・Rimは Color/Width/FresnelPower/NoiseScale/ScrollSpeed/Time のみ使う
struct KdAuraStyle
{
	Math::Vector3	Color = { 1.5f, 0.35f, 0.05f };		// 縁の色(HDR)
	float			Intensity = 0.0f;

	Math::Vector3	CoreColor = { 2.5f, 1.6f, 0.5f };	// 炎の芯の色(HDR。Flameのみ)
	float			Width = 0.08f;						// 法線方向の膨らみ量(ワールド単位)

	float			FresnelPower = 1.5f;				// 大きいほど輪郭側だけが見える
	float			NoiseScale = 0.8f;					// ゆらぎの細かさ(ワールド座標への倍率)
	float			ScrollSpeed = 0.6f;					// 炎が上へ流れる速さ
	float			Time = 0.0f;						// ゆらぎ用の経過時間

	float			Rise = 0.25f;						// 上向きの面を持ち上げる量(炎の背丈)
	float			BaseY = 0.0f;						// 炎の根元のワールドY
	float			Height = 2.0f;						// 根元から先端までの高さ
	float			Softness = 0.15f;					// 炎の縁のぼかし

	int				Kind = 0;
	float			Fade = 1.0f;						// 1=通常 0=透明(ディゾルブ連動)
	float			_blank[2] = { 0.0f, 0.0f };
};

class KdStandardShader
{
public:
	// スキンメッシュ対応
	static const int maxBoneBufferSize = 300;

	// 定数バッファ(オブジェクト単位更新)
	struct cbObject
	{
		// UV操作
		Math::Vector2	UVOffset = { 0.0f, 0.0f };
		Math::Vector2	UVTiling = { 1.0f, 1.0f };

		// フォグ有効
		int				FogEnable = 1;

		// エミッシブのみの描画
		int				OnlyEmissie = 0;

		// スキンメッシュオブジェクトかどうか(スキンメッシュ対応)
		int				IsSkinMeshObj = 0;

		int				ForceMaxDepth = 0;

		// ディゾルブ関連
		float			DissolveThreshold = 0.0f;	// 0 ～ 1
		float			DissolveEdgeRange = 0.03f;	// 0 ～ 1
		float			_blankBeforeDissolve[2] = { 0.0f, 0.0f };	// HLSL側でg_dissolveEmissiveが16byte境界に押し出される分のパディング

		Math::Vector3	DissolveEmissive = { 0.0f, 1.0f, 1.0f };

		float			OutlineWidth = 0.0f;	// 輪郭線(裏面拡大)の太さ。0なら通常描画(64byte境界の末尾に収まる)

		KdInkStyle		Ink;					// 墨の濃淡変換(64byte)

		KdAuraStyle		Aura;					// オーラ(80byte)
	};

	// 定数バッファ(メッシュ単位更新)
	struct cbMesh
	{
		Math::Matrix	mW;
	};

	// 定数バッファ(マテリアル単位更新)
	struct cbMaterial
	{
		Math::Vector4	BaseColor = { 1.0f, 1.0f, 1.0f, 1.0f };

		Math::Vector3	Emissive = { 1.0f, 1.0f, 1.0f };
		float			Metallic = 0.0f;

		float			Roughness = 1.0f;
		float			_blank[3] = { 0.0f, 0.0f ,0.0f };
	};

	// 定数バッファ(ボーン単位更新：スキンメッシュ対応)
	struct cbBone {
		Math::Matrix mBones[300];
	};

	struct cbSkyDome
	{
		float EdgeFadeBottomY = 0.0f;
		float EdgeFadeTopY = 0.0f;
		float _blank[2] = { 0.0f, 0.0f };
	};

	// 定数バッファ(速度バッファ用：前フレームの情報。スキンメッシュのLit描画時のみEnable=1)
	struct cbMotion
	{
		Math::Matrix	PrevViewProj;
		Math::Matrix	PrevWorld;
		int				Enable = 0;
		int				_blank[3] = { 0, 0, 0 };
	};

	// 定数バッファ(前フレームのボーン行列)
	struct cbPrevBone
	{
		Math::Matrix mPrevBones[300];
	};

	// 定数バッファ(床の墨。HLSL側inc_KdFluidFloor.hlsliのcbFluidFloorと並びを一致させること)
	struct cbFluidFloor
	{
		Math::Vector2	MapOrigin = { 0.0f, 0.0f };	// 流体マップのワールドXZ最小値
		Math::Vector2	MapSize = { 1.0f, 1.0f };	// 流体マップのワールドXZの大きさ

		float			Absorb = 3.5f;				// 墨の濃さ
		float			FloorY = 0.0f;				// 床の高さ
		float			FloorBand = 0.05f;			// 床とみなす高さの幅
		float			Time = 0.0f;				// 経過時間(秒。波紋の開始時刻と同じ基準)

		float			RingSpeed = 2.5f;			// 波紋の広がる速さ(m/秒)
		float			RingLife = 1.2f;			// 波紋の寿命(秒)
		float			RingWidth = 0.3f;			// 波紋の山の幅(m)
		float			_blank = 0.0f;

		Math::Vector4	Rings[8];					// 波紋。xy=中心のワールドXZ、z=開始時刻、w=強さ(0で未使用)
	};

	// HLSL側のregister(bN)と一致させること(他のcbufferと重ならない番号にする)
	static const int kMotionCBSlot = 5;
	static const int kPrevBoneCBSlot = 6;

	// オーラ描画用のテクスチャ/サンプラーのスロット(HLSL側PS_Auraと一致させること)
	static const int kAuraNoiseSlot = 12;
	static const int kAuraSamplerSlot = 2;

	// キャラクター専用シャドウマップのスロット(HLSL側PS_Litのt13と一致させること)
	static const int kCharaShadowSlot = 13;

	// 床の墨のテクスチャ/定数バッファのスロット(HLSL側inc_KdFluidFloor.hlsliのt14/b12と一致させること)
	static const int kFluidTexSlot = 14;
	static const int kFluidCBSlot = 12;



	//================================================
	// 設定・取得
	//================================================

	// UVタイリング設定
	void SetUVTiling(const Math::Vector2& tiling)
	{
		m_cb0_Obj.Work().UVTiling = tiling;

		m_dirtyCBObj = true;
	}

	// UVオフセット設定
	void SetUVOffset(const Math::Vector2& offset)
	{
		m_cb0_Obj.Work().UVOffset = offset;

		m_dirtyCBObj = true;
	}

	// フォグ有効/無効
	void SetFogEnable(bool enable)
	{
		m_cb0_Obj.Work().FogEnable = enable;

		m_dirtyCBObj = true;
	}

	void SetForceMaxDepth(bool enable)
	{
		m_cb0_Obj.Work().ForceMaxDepth = enable;
		m_dirtyCBObj = true;
	}

	// 輪郭線の太さ設定(ワールド単位)。0より大きい間は墨一色の輪郭パスとして描画される
	void SetOutlineWidth(float width)
	{
		m_cb0_Obj.Work().OutlineWidth = width;
		m_dirtyCBObj = true;
	}

	// 墨の濃淡変換の設定。描画後に自動で初期値へ戻る
	void SetInkStyle(const KdInkStyle& style)
	{
		m_cb0_Obj.Work().Ink = style;
		m_dirtyCBObj = true;
	}

	// オーラの設定。描画後に自動で初期値へ戻る
	void SetAuraStyle(const KdAuraStyle& style)
	{
		m_cb0_Obj.Work().Aura = style;
		m_dirtyCBObj = true;
	}

	// オーラのゆらぎ用ノイズテクスチャ設定(BeginAura後に呼ぶ)
	void SetAuraNoiseTexture(KdTexture& noise)
	{
		KdDirect3D::Instance().WorkDevContext()->PSSetShaderResources(kAuraNoiseSlot, 1, noise.WorkSRViewAddress());
	}

	// 床の墨(Litパス中のみ有効)。ステージ描画の前後でSet/Clearを対にして呼ぶ
	void SetFluidFloor(KdTexture& density, const cbFluidFloor& params);
	void ClearFluidFloor();

	// ディゾルブ設定
	void SetDissolve(float threshold, const float* range = nullptr, const Math::Vector3* edgeColor = nullptr)
	{
		auto& cbObj = m_cb0_Obj.Work();

		cbObj.DissolveThreshold = threshold;

		if (range)
		{
			cbObj.DissolveEdgeRange = *range;
		}

		if (edgeColor)
		{
			cbObj.DissolveEmissive = *edgeColor;
		}

		m_dirtyCBObj = true;
	}

	// ディゾルブテクスチャ設定
	void SetDissolveTexture(KdTexture& dissolveMask)
	{
		KdDirect3D::Instance().WorkDevContext()->PSSetShaderResources(11, 1, dissolveMask.WorkSRViewAddress());
	}

	// デフォルトディゾルブテクスチャ設定
	void SetDefaultDissolveTexture(std::shared_ptr<KdTexture>& spDissolveMask)
	{
		if (!spDissolveMask) { return; }

		m_dissolveTex = spDissolveMask;

		SetDissolveTexture(*spDissolveMask);
	}

	// デフォルトのディゾルブテクスチャに戻す
	void ResetDissolveTexture()
	{
		if (!m_dissolveTex) { return; }

		SetDissolveTexture(*m_dissolveTex);
	}

	void SetSkyDomeEdgeFade(float bottomY, float topY)
	{
		auto& sd = m_cb4_SkyDome.Work();
		sd.EdgeFadeBottomY = bottomY;
		sd.EdgeFadeTopY = topY;
		m_cb4_SkyDome.Write();

		// 描画後のResetCBObject()でフェード設定も初期値へ戻す
		m_dirtyCBObj = true;
	}

	//================================================
	// 各定数バッファの取得
	//================================================
	const cbObject& GetObjectCB() const { return m_cb0_Obj.Get(); }

	const cbMesh& MeshCB() const { return m_cb1_Mesh.Get(); }

	const cbMaterial& WorkMaterialCB() const { return m_cb2_Material.Get(); }

	// スキンメッシュ対応
	const cbBone& WorkBoneCB() const { return m_cb3_Bone.Get(); }

	//================================================
	// 描画準備
	//================================================
	// 陰影をつけるオブジェクト等を描画する前後に行う
	void BeginLit();
	void EndLit();

	// 陰影をつけないオブジェクト等を描画する前後に行う
	void BeginUnLit();
	void EndUnLit();

	// オーラ(法線方向に膨らませた加算シェル)を描画する前後に行う。UnLitパス内で呼ぶ前提
	void BeginAura();
	void EndAura();

	// 最も初めに行う、光を遮るオブジェクトを描画する前後に行う
	void BeginGenerateDepthMapFromLight();
	void EndGenerateDepthMapFromLight();

	// キャラクターだけを描く専用の深度マップ(屋根の影の中でも影を出す用)。通常の深度描画の後に行う
	void BeginGenerateCharaDepthMapFromLight();
	void EndGenerateCharaDepthMapFromLight();

	//================================================
	// 描画関数
	//================================================
	// メッシュ描画
	void DrawMesh(const KdMesh* mesh, const Math::Matrix& mWorld, const std::vector<KdMaterial>& materials,
		const Math::Vector4& col, const Math::Vector3& emissive);

	// モデルデータ描画：アニメーションに非対応
	void DrawModel(const KdModelData& rModel, const Math::Matrix& mWorld = Math::Matrix::Identity,
		const Math::Color& colRate = kWhiteColor, const Math::Vector3& emissive = Math::Vector3::Zero);

	// モデルワーク描画：アニメーションに対応
	void DrawModel(KdModelWork& rModel, const Math::Matrix& mWorld = Math::Matrix::Identity,
		const Math::Color& colRate = kWhiteColor, const Math::Vector3& emissive = Math::Vector3::Zero);

	// 任意の頂点群からなるポリゴン描画
	void DrawPolygon(const KdPolygon& poly, const Math::Matrix& mWorld = Math::Matrix::Identity,
		const Math::Color& colRate = kWhiteColor, const Math::Vector3& emissive = Math::Vector3::Zero);

	// 任意の頂点群からなるポリゴンライン描画
	void DrawVertices(const std::vector<KdPolygon::Vertex>& vertices, const Math::Matrix& mWorld = Math::Matrix::Identity,
		const Math::Color& colRate = kWhiteColor);

	// 地面描画(y=0の無限平面)：centerのXZに追従する巨大クアッドをワールド座標基準のUVでタイリングする
	// ・halfSize … クアッド半径(フォグが飽和する距離以上にする) / tileSize … 1タイルのワールドサイズ
	void DrawGround(const KdMaterial& material, const Math::Vector3& center, float halfSize, float tileSize);

	//================================================
	// 初期化・解放
	//================================================

	// 初期化
	bool Init();
	// 解放
	void Release();

	~KdStandardShader()
	{
		Release();
	}

	std::shared_ptr<KdTexture>& GetDepthTex() { return m_depthMapFromLightRTPack.m_RTTexture; }

	// 速度バッファ用：1フレームに1回、3D描画の後に呼ぶ(履歴の世代とカメラ行列を進める)
	void NextFrame();

	// カメラカット・シーン切替時に呼ぶ(前フレームの履歴を捨てる)
	void ResetMotionHistory();

private:

	// マテリアルのセット
	void WriteMaterial(const KdMaterial& material, const Math::Vector4& colRate, const Math::Vector3& emiRate);

	// ポリゴンの法線情報を2Dように書き換える
	void ConvertNormalsFor2D(std::vector<KdPolygon::Vertex>& target, const Math::Matrix& mWorld);

	// 定数バッファを初期状態に戻す
	void ResetCBObject();

	// スキンメッシュ有効かどうか(スキンメッシュ対応)
	void SetIsSkinMeshObj(bool isSkinMEshObj)
	{
		if (m_cb0_Obj.Work().IsSkinMeshObj != (int)isSkinMEshObj)
		{
			m_cb0_Obj.Work().IsSkinMeshObj = isSkinMEshObj;
			m_dirtyCBObj = true;
		}
	}

	// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
	// Lit：陰影をつけるオブジェクトの描画用（不透明な物体やキャラクタの板ポリなど
	// 平行光・点光源などの影響を受け角度によって色を変化させるオブジェクトを描画するシェーダー
	// ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== =====
	// UnLit：陰影のつかないオブジェクトの描画用（エフェクトや透明な物体など
	// 光の計算を行わずマテリアルの色をそのまま出力するシェーダー
	// ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== =====
	// GenDepthFromLight：光から見たオブジェクトの距離を赤で出力用
	// Litシェーダーで影の描画を行うために必要な情報テクスチャを作成するシェーダー
	// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////

	// 頂点シェーダー
	ID3D11VertexShader* m_VS_Lit = nullptr;					// 陰影あり
	ID3D11VertexShader* m_VS_UnLit = nullptr;				// 陰影なし
	ID3D11VertexShader* m_VS_GenDepthFromLight = nullptr;	// 光からの深度
	ID3D11VertexShader* m_VS_Aura = nullptr;				// オーラ(スキニング+法線押し出し)

	// 頂点入力レイアウト
	ID3D11InputLayout* m_inputLayout = nullptr;

	// ピクセルシェーダー
	ID3D11PixelShader* m_PS_Lit = nullptr;					// 陰影あり
	ID3D11PixelShader* m_PS_UnLit = nullptr;				// 陰影なし
	ID3D11PixelShader* m_PS_GenDepthFromLight = nullptr;	// 光からの深度
	ID3D11PixelShader* m_PS_Aura = nullptr;					// オーラ(フレネル+ノイズ)

	// テクスチャ
	std::shared_ptr<KdTexture>	m_dissolveTex = nullptr;	// ディゾルブで使用するデフォルトテクスチャ

	// 定数バッファ
	KdConstantBuffer<cbObject>		m_cb0_Obj;				// オブジェクト単位で更新
	KdConstantBuffer<cbMesh>		m_cb1_Mesh;				// メッシュ毎に更新
	KdConstantBuffer<cbMaterial>	m_cb2_Material;			// マテリアル毎に更新
	KdConstantBuffer<cbBone>		m_cb3_Bone;				// ボーン事に更新(スキンメッシュ対応「)
	KdConstantBuffer<cbSkyDome>		m_cb4_SkyDome;			// スカイドーム用
	KdConstantBuffer<cbMotion>		m_cb5_Motion;			// 速度バッファ用(前フレームのVP・ワールド)
	KdConstantBuffer<cbPrevBone>	m_cb6_PrevBone;			// 速度バッファ用(前フレームのボーン)
	KdConstantBuffer<cbFluidFloor>	m_cb12_FluidFloor;		// 床の墨用

	ID3D11PixelShader* m_PS_LitFluid = nullptr;	// 陰影あり+床の墨
	bool		m_litActive = false;			// Litパス中のみtrue
	bool		m_fluidFloorActive = false;		// 墨入りPSへ切り替え中

	KdRenderTargetPack	m_depthMapFromLightRTPack;
	KdRenderTargetPack	m_charaDepthMapRTPack;		// キャラクター専用の光からの深度
	KdRenderTargetChanger m_depthMapFromLightRTChanger;

	// 光からの深度描画の共通処理(書き込み先のRTだけが違う)
	void BeginDepthPass(KdRenderTargetPack& rtPack);

	// 速度バッファ用の履歴(モデルワーク単位)
	struct MotionHistory
	{
		Math::Matrix CurWorld;
		Math::Matrix PrevWorld;
		std::vector<Math::Matrix> CurBones;
		std::vector<Math::Matrix> PrevBones;
		int64_t Frame = -1;		// 最後に描画されたフレーム
	};
	std::unordered_map<const KdModelWork*, MotionHistory> m_motionHistory;

	Math::Matrix	m_prevViewProj;
	bool			m_hasPrevViewProj = false;
	int64_t			m_frameIndex = 0;
	bool			m_motionActive = false;		// Litパス中のみtrue

	// 前フレーム情報を履歴から取り出してGPUへ転送する
	void WriteMotion(const KdModelWork* key, const Math::Matrix& mWorld, int boneCount);

	// 速度の出力を止める(以降の静的メッシュは速度なし扱い)
	void ClearMotionEnable();

	bool		m_dirtyCBObj = false;						// 定数バッファのオブジェクトに変更があったかどうか
};