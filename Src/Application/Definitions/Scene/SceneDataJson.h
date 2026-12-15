#pragma once

#include "Application/Definitions/Json/KdJson.h"
#include "Application/Definitions/Scene/SceneData.h"

// SceneDataのJSON変換。キーはメンバ名と同じで、未指定のキーは空文字になる。
// フィールド追加時はSceneData.hとこのファイルの両方に足すこと。

COMPONENT_PARAMS_DEFINE_TYPE(SceneData, map, environment, camera)
