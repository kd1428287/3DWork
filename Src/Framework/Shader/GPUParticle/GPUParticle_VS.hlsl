#include "../inc_KdCommon.hlsli"
#include "inc_GPUParticleShader.hlsli"

// パーティクル本体バッファ(読み取り専用)
StructuredBuffer<Particle> g_ParticleBuffer : register(t0);

// 板ポリの四隅のオフセット(中心からの相対位置)
static const float2 kQuadOffset[4] =
{
	float2(-0.5f, 0.5f),
	float2(0.5f, 0.5f),
	float2(-0.5f, -0.5f),
	float2(0.5f, -0.5f),
};

// 板ポリの四隅のUV座標(kQuadOffsetと対応)
static const float2 kQuadUV[4] =
{
	float2(0, 0),
	float2(1, 0),
	float2(0, 1),
	float2(1, 1),
};

//====================================================================
// ストレッチビルボード関連の固定値
// 長さの上限倍率はLayer単位のParticle::StretchMaxMul(既定6)で指定する。
// 下限倍率と「静止」とみなす速度の閾値は、暴走防止の固定値のままにしている
//====================================================================
static const float kStretchMinLenMul = 1.0f;
static const float kStretchMinSpeed = 0.001f;

// 近接フェードの閾値（単位はワールド空間の距離・奥行き）
// fadeStart より近づくとフェード開始、fadeEnd 以下で完全透明(alpha = 0)
static const float kNearFadeStart = 1.5f;
static const float kNearFadeEnd = 0.3f;

// 粒子ごとのノイズUVオフセット(インスタンスIDから疑似乱数を作る)
float2 HashSeed(uint id)
{
	uint h = id * 747796405u + 2891336453u;
	h = ((h >> ((h >> 28u) + 4u)) ^ h) * 277803737u;
	h = (h >> 22u) ^ h;
	return float2(h & 0xFFFFu, (h >> 16u) & 0xFFFFu) / 65535.0;
}

//================================
// 頂点シェーダ：頂点バッファを使わず、
// SV_VertexID(0～3)とSV_InstanceID(パーティクル番号)だけで
// カメラ方向を向いた板ポリ(ビルボード)を1枚組み立てる
//
// Particle::BillboardModeがStretch(1.0)のパーティクルは、
// スクリーン空間へ投影した速度方向に伸びる板ポリになる
//================================
VSOutput main(uint vertID : SV_VertexID, uint instID : SV_InstanceID)
{
	VSOutput Out = (VSOutput) 0;

	Particle p = g_ParticleBuffer[instID];

	// LifeRateはこの後のsize/color補間の両方で使うので先に計算しておく
	Out.LifeRate = (p.LifeMax > 0) ? saturate(p.Life / p.LifeMax) : 0;

// 死亡中のパーティクルは面積0にして描画結果に影響しないようにする
	float size = lerp(p.SizeStart, p.SizeEnd, 1 - Out.LifeRate);
	
	// ビュー行列(row_major)の列から、カメラのワールド空間での右方向・上方向を取り出す
	// ※mul(v, mView)というベクトル×行列の掛け方をしている場合、
	//   ビュー行列の各「列」がカメラのワールド空間での軸ベクトルになる
	float3 camRight = float3(g_mView._11, g_mView._21, g_mView._31);
	float3 camUp = float3(g_mView._12, g_mView._22, g_mView._32);

	// 板ポリのローカル軸(camRight/camUp平面上の2D方向)と、幅・高さの長さ(sizeと同じ単位)
	// デフォルトはNormal(カメラ正面の正方形)のままの値
	float2 quadRightAxis = float2(1, 0);
	float2 quadUpAxis = float2(0, 1);
	float quadWidthLen = size;
	float quadHeightLen = size;

	if (p.BillboardMode > 1.5f)
	{
	// Beam：方向(Axis/baseDir)には一切依存せず、常に画面の水平方向へ伸ばす
		quadUpAxis = float2(1, 0); // 伸びる方向 = 画面右方向(camRight)固定
		quadRightAxis = float2(0, -1); // 直交方向。巻き順(背面カリング対策)を保つため(1,0)から90度回した値にしている

	// 長さはsize(=SizeStart→SizeEnd補間済み)をそのまま使う。中心から±size/2で両端に伸びる
		quadHeightLen = size;
		quadWidthLen = p.StretchScale; // Beamでは「幅」として読み替える
	}
	else if (p.BillboardMode > 0.5f)
	{
		// 速度をスクリーン(camRight/camUp)平面へ投影する。
		// camRight/camUp/カメラ視線方向は正規直交基底なので、この2成分が
		// そのままスクリーン空間での速度ベクトルになる
		float2 screenVel = float2(dot(p.Velocity, camRight), dot(p.Velocity, camUp));
		float screenSpeed = length(screenVel);

		if (screenSpeed > kStretchMinSpeed)
		{
			// 速度方向を新しい上方向(伸びる方向)、それと直交する方向を新しい右方向にする
			// ※(quadRightAxis, quadUpAxis)の向き(行列式の符号)を元の(camRight, camUp)と
			//   揃えないと、板ポリの巻き順が反転して背面カリングで消えてしまう点に注意
			//   (float2(-y, x)ではなくfloat2(y, -x)にすることで向きを保っている)
			quadUpAxis = screenVel / screenSpeed;
			quadRightAxis = float2(quadUpAxis.y, -quadUpAxis.x);

			float stretchedLen = size * kStretchMinLenMul + screenSpeed * p.StretchScale;
			quadHeightLen = clamp(stretchedLen, size * kStretchMinLenMul, size * max(p.StretchMaxMul, kStretchMinLenMul));
			// 幅(quadWidthLen)は変えない。速いほど鋭く見せたい場合はここをscreenSpeedに応じて狭める
		}
		// screenSpeedが閾値以下(ほぼ静止)の場合は、初期値(通常の正方形ビルボード)の
		// ままにして自然にフォールバックさせる
	}

	float3 stretchRight = camRight * quadRightAxis.x + camUp * quadRightAxis.y;
	float3 stretchUp = camRight * quadUpAxis.x + camUp * quadUpAxis.y;

	float3 wPos = p.Position
		+ stretchRight * kQuadOffset[vertID].x * quadWidthLen
		+ stretchUp * kQuadOffset[vertID].y * quadHeightLen;

	float4 vPos = mul(float4(wPos, 1.0f), g_mView);
	Out.Pos = mul(vPos, g_mProj);

	Out.UV = kQuadUV[vertID];
	Out.Seed = HashSeed(instID);

	// 発生直後(LifeRate=1)はColorStart、消滅直前(LifeRate=0)はColorへ補間
	Out.Color = lerp(p.ColorStart, p.Color, 1.0f - Out.LifeRate);

	// カメラ手前での「ぶつかり感」を抑える近接フェード
	// ※g_mView が左手系で前方が +Z なら vPos.z、右手系で前方が -Z なら -vPos.z を使う
	float camDist = vPos.z; // 必要に応じて符号を調整
	float nearFade = saturate((camDist - kNearFadeEnd) / max(kNearFadeStart - kNearFadeEnd, 1e-5f));
	Out.Color.a *= nearFade;

	// 発生直後のフェードイン(0で無効)
	float age = 1.0f - Out.LifeRate;
	Out.Color.a *= (p.FadeIn > 0.0f) ? saturate(age / p.FadeIn) : 1.0f;

	// 粒ごとの位相できらめかせる(0で無効)。Lifeは減る一方なので時間の代わりに使う
	float twinkle = 0.5f + 0.5f * sin(p.Life * p.TwinkleSpeed + Out.Seed.x * 6.2832f);
	Out.Color.rgb *= 1.0f - p.TwinkleAmount * twinkle;
	
	return Out;
}
