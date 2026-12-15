#pragma once
#include <string>

// マップ上に置く、カメラ設定用のデータ専用エンティティ(コンポーネント名"CameraSettings")。
// SpawnMarkerと同じ仕組みで、実体は作らずMapLoaderが回収する。
// マップに1つだけ置く想定(2つ目以降は警告して無視される)。
//
// profileはcamera_profiles.jsonのプロファイル名。空なら"default"になる。
// マップ固有の調整が必要な場合は、そのマップ用のプロファイルをcamera_profiles.jsonに追加して
// 名前で指定する(値そのものはマップに持たない)。
struct CameraSettingsParams
{
	std::string profile;
};
