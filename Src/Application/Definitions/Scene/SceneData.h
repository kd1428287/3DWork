#pragma once

#include <string>

// ============================================================
// シーンが使うデータファイルの一覧表。パラメータは持たず、各JSONのパスだけを指す。
// 空の項目は使わない(カメラのみ、空なら既定のプロファイルファイルを使う)。
// ============================================================
struct SceneData
{
	std::string map;			// マップJSON(MapEditorの形式)
	std::string environment;	// 環境JSON(EnvironmentData)
	std::string camera;			// カメラプロファイルJSON(CameraProfileFile)
};
