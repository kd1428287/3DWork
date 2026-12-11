// フォグ共通処理。inc_KdStandardShader.hlsli と ../inc_KdCommon.hlsli の後にインクルードすること

// ForceMaxDepth(空)は実距離が小さいため、フォグ計算にはこの仮想距離を使う
static const float kSkyFogDist = 1000.0;

float3 ApplyFog(float3 color, float3 wPos)
{
	if (!g_FogEnable) { return color; }

	float camDist = g_ForceMaxDepth ? kSkyFogDist : length(g_CamPos - wPos);

	// 高さフォグ
	if (g_HeightFogEnable && wPos.y < g_HeightFogTopValue)
	{
		float distRate = saturate(camDist / max(g_HeightFogDistance, 0.0001));
		distRate *= distRate;

		float heightRange = max(g_HeightFogTopValue - g_HeightFogBottomValue, 0.0001);
		float heightRate = 1 - saturate((wPos.y - g_HeightFogBottomValue) / heightRange);

		color = lerp(color, g_HeightFogColor, heightRate * distRate);
	}

	// 距離フォグ(1=近い ～ 0=遠い)
	if (g_DistanceFogEnable)
	{
		float f = saturate(exp(-camDist * g_DistanceFogDensity));
		color = lerp(g_DistanceFogColor, color, f);
	}

	return color;
}
