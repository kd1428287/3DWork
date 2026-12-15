#pragma once

#include <array>
#include <string>

// ============================================================
// シーンの見た目(ライト・フォグ・ポストプロセス)を表すデータ。
// 既定値は仮の中立値。JSONで未指定のキーはこの値になり、
// 適用時は全項目を書き込むので、前のシーンの値は持ち越されない。
// ============================================================

struct DirLightData
{
	Math::Vector3 direction = { -0.5f, -1.0f, 0.5f };
	Math::Vector3 color = { 1.0f, 1.0f, 1.0f };
	std::array<float, 2> shadowArea = { 100.0f, 100.0f };	// 影を描く範囲(幅, 奥行き)
	float shadowHeight = 100.0f;
};

struct HeightFogData
{
	Math::Vector3 color = { 0.5f, 0.5f, 0.5f };
	float top = 10.0f;
	float bottom = 0.0f;
	float distance = 100.0f;
};

struct FogData
{
	bool distanceEnable = false;
	bool heightEnable = false;
	HeightFogData height;
};

struct MotionBlurData
{
	bool enabled = false;
	float strength = 0.0f;
	float maxLength = 0.08f;
	float objectStrength = 1.0f;
};

// 画面全体に重ねる質感テクスチャ。textureが空なら変更せず、intensity=0で見えなくなる
struct SurfaceData
{
	std::string texture;
	float intensity = 0.0f;
	std::array<float, 2> lumaRange = { 0.0f, 1.0f };
	std::array<float, 2> tiling = { 1.0f, 1.0f };
	std::array<float, 2> offset = { 0.0f, 0.0f };
	float jitter = 0.0f;
};

struct PostProcessData
{
	float farClip = 1000.0f;
	float focusNear = 0.0f;
	float focusFar = 1000.0f;
	float exposure = 1.0f;
	float contrast = 1.0f;
	float saturation = 1.0f;
	float temperature = 0.0f;
	float tint = 0.0f;
	MotionBlurData motionBlur;
	SurfaceData surface;
};

struct EnvironmentData
{
	DirLightData dirLight;
	std::array<float, 4> ambient = { 0.3f, 0.3f, 0.3f, 1.0f };
	FogData fog;
	PostProcessData post;
};
