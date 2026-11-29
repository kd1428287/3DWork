// 床の墨。KdStandardShader_PS_LitFluidでのみ使う
Texture2D g_fluidTex : register(t14);

#define FLUID_RING_COUNT 8	// KdStandardShader::cbFluidFloor::Ringsの数と一致させること

// KdStandardShader::cbFluidFloorと並びを一致させること
cbuffer cbFluidFloor : register(b12)
{
	float2	g_FluidOrigin;		// 流体マップのワールドXZ最小値
	float2	g_FluidSize;		// 流体マップのワールドXZの大きさ

	float	g_FluidAbsorb;		// 墨の濃さ
	float	g_FluidFloorY;		// 床の高さ
	float	g_FluidFloorBand;	// 床とみなす高さの幅
	float	g_FluidTime;		// 経過時間(秒)

	float	g_FluidRingSpeed;	// 波紋の広がる速さ(m/秒)
	float	g_FluidRingLife;	// 波紋の寿命(秒)
	float	g_FluidRingWidth;	// 波紋の山の幅(m)
	float	_fluidBlank;

	float4	g_FluidRings[FLUID_RING_COUNT];	// xy=中心のワールドXZ、z=開始時刻、w=強さ
};

static const float kFluidRingRefract = 0.4;	// 波紋で墨を読む位置がずれる量(m)
static const float kFluidRingShade   = 0.3;	// 波紋の明暗の強さ

// 確認用(0:通常 1:マップのUVを表示 2:濃度を表示)
static const int kFluidDebug = 0;

// 踏んだ位置から広がる波紋。xy=墨を読む位置のずれ(m)、z=明暗
float3 FluidRipple(float2 xz)
{
	float3 result = 0.0;

	[unroll]
	for (int i = 0; i < FLUID_RING_COUNT; ++i)
	{
		float4 ring = g_FluidRings[i];
		float age = g_FluidTime - ring.z;
		if (ring.w <= 0.0 || age < 0.0 || age > g_FluidRingLife) { continue; }

		float2 d = xz - ring.xy;
		float dist = max(length(d), 1e-4);
		float t = (dist - g_FluidRingSpeed * age) / g_FluidRingWidth;

		// 波の山(ガウス)の傾き。山の内側は明るく外側は暗くなり、外向きに屈折する。時間とともに弱まる
		float slope = -2.0 * t * exp(-t * t) * ring.w * (1.0 - age / g_FluidRingLife);

		result.xy += d / dist * slope * kFluidRingRefract;
		result.z += slope;
	}

	return result;
}

// 床の面(上向き・指定の高さ・マップ内)にだけ、濃度に応じて墨を掛け、波紋の明暗を付ける
float3 ApplyFluidFloor(float3 color, float3 wPos, float3 wN, SamplerState ss)
{
	float2 uv = (wPos.xz - g_FluidOrigin) / g_FluidSize;
	float2 inside = step(0.0, uv) * step(uv, 1.0);
	float up = smoothstep(0.85, 0.95, normalize(wN).y);
	float onFloor = 1.0 - smoothstep(0.0, g_FluidFloorBand, abs(wPos.y - g_FluidFloorY));

	float mask = inside.x * inside.y * up * onFloor;

	float3 ripple = FluidRipple(wPos.xz);
	float density = g_fluidTex.SampleLevel(ss, saturate(uv + ripple.xy / g_FluidSize), 0).x;

	if (kFluidDebug == 1) { return lerp(color, float3(saturate(uv), 0.0), mask); }
	if (kFluidDebug == 2) { return lerp(color, density.xxx, mask); }

	// Displayパスと同じ吸収式(青を少し残す)
	float3 result = color * exp(-density * mask * g_FluidAbsorb * float3(1.0, 1.0, 0.9));

	return result * max(1.0 + ripple.z * kFluidRingShade * mask, 0.0);
}
