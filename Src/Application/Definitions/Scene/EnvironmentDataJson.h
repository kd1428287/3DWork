#pragma once

#include "Application/Definitions/Json/KdJson.h"
#include "Application/Definitions/Scene/EnvironmentData.h"

// EnvironmentDataのJSON変換。キーはメンバ名と同じで、未指定のキーは既定値になる。
// フィールド追加時はEnvironmentData.hとこのファイルの両方に足すこと。

COMPONENT_PARAMS_DEFINE_TYPE(DirLightData, direction, color, shadowArea, shadowHeight)
COMPONENT_PARAMS_DEFINE_TYPE(HeightFogData, color, top, bottom, distance)
COMPONENT_PARAMS_DEFINE_TYPE(FogData, distanceEnable, heightEnable, height)
COMPONENT_PARAMS_DEFINE_TYPE(MotionBlurData, enabled, strength, maxLength, objectStrength)
COMPONENT_PARAMS_DEFINE_TYPE(SurfaceData, texture, intensity, lumaRange, tiling, offset, jitter)
COMPONENT_PARAMS_DEFINE_TYPE(PostProcessData,
	farClip, focusNear, focusFar, exposure, contrast, saturation, temperature, tint, motionBlur, surface)
COMPONENT_PARAMS_DEFINE_TYPE(EnvironmentData, dirLight, ambient, fog, post)
