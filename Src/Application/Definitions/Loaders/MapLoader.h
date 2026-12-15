#pragma once
#include <optional>
#include "Application/Definitions/Map/SpawnMarker.h"
#include "Application/Definitions/Map/CameraSettings.h"

class ObjectManager;
class TerrainFactory;

class MapLoader
{
public:
	/**
	 * @brief JSONファイル(MapEditorが保存した形式)からマップを読み込み、オブジェクトを生成する
	 * @param jsonFilePath 読み込むファイルのパス(MapEditorのSave先と同じスキーマ・
	 *        MapData.h の LoadMapFile() 経由で読む。旧バージョンの形式も自動変換される)
	 * @param objectManager オブジェクト管理システム
	 * @param terrainFactory 構築を委譲するファクトリー
	 * @param outMarkers SpawnMarkerを持つエンティティの回収先(生成はしない)。不要ならnullptr
	 * @param outCamera CameraSettingsを持つエンティティの回収先(生成はしない)。マップに無ければnulloptになる。
	 *        2つ以上ある場合は最初の1つだけを使う。不要ならnullptr
	 * @return 読み込み成功可否(ファイルが無い/JSONとして壊れている場合のみfalse。
	 *         個々のエンティティのフィールド欠落は該当エンティティをスキップするのみで、
	 *         全体の失敗としては扱わない)
	 */
	bool LoadMapFromJson(const std::string& jsonFilePath,
		ObjectManager& objectManager,
		TerrainFactory& terrainFactory,
		std::vector<SpawnMarkerDef>* outMarkers = nullptr,
		std::optional<CameraSettingsParams>* outCamera = nullptr);
};
