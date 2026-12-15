#include "MapLoader.h"
#include "Application/Factories/GamePlay/Map/TerrainFactory.h"
#include "../Map/MapData.h"
#include "Application/Definitions/Map/SpawnMarkerJson.h"
#include "Application/Factories/Json/CameraSettingsJson.h"

namespace
{
	// SpawnMarkerを持つエンティティならoutへ追加してtrue。paramsが不正ならroleがNoneのまま回収する
	bool TryExtractSpawnMarker(const MapEntity& entity, std::vector<SpawnMarkerDef>& out)
	{
		for (const auto& c : entity.components)
		{
			if (c.type != "SpawnMarker") continue;

			SpawnMarkerParams p;
			try { p = c.params.get<SpawnMarkerParams>(); }
			catch (const nlohmann::json::exception&) {}

			out.push_back({ entity.id, p.role, p.prefab, entity.pos, entity.rotation });
			return true;
		}
		return false;
	}

	// CameraSettingsを持つエンティティならoutへ回収してtrue。paramsが不正ならprofileが空のまま回収する。
	// マップに置けるのは1つだけ。2つ目以降は回収はする(オブジェクトとして生成しない)が、値は使わない
	bool TryExtractCameraSettings(const MapEntity& entity, std::optional<CameraSettingsParams>& out)
	{
		for (const auto& c : entity.components)
		{
			if (c.type != "CameraSettings") continue;

			CameraSettingsParams p;
			try { p = c.params.get<CameraSettingsParams>(); }
			catch (const nlohmann::json::exception&) {}

			if (out)
			{
				std::cerr << "[MapLoader Warning] Multiple CameraSettings found. Using the first one (ignored entity id: "
					<< entity.id << ")" << std::endl;
			}
			else
			{
				out = std::move(p);
			}
			return true;
		}
		return false;
	}
}

bool MapLoader::LoadMapFromJson(const std::string& jsonFilePath, ObjectManager& objectManager,
	TerrainFactory& terrainFactory, std::vector<SpawnMarkerDef>* outMarkers,
	std::optional<CameraSettingsParams>* outCamera)
{
	MapFile mapFile;
	if (!LoadMapFile(jsonFilePath, mapFile))
	{
		std::cerr << "[MapLoader Error] Failed to load map JSON: " << jsonFilePath << std::endl;
		return false;
	}

	std::vector<SpawnMarkerDef> markers;
	std::optional<CameraSettingsParams> camera;
	for (const auto& entity : mapFile.entities)
	{
		if (TryExtractSpawnMarker(entity, markers)) continue;
		if (TryExtractCameraSettings(entity, camera)) continue;
		terrainFactory.CreateFromData(objectManager, entity);
	}

	std::cout << "[MapLoader] Map loaded: " << jsonFilePath
		<< " (entities: " << mapFile.entities.size()
		<< ", spawn markers: " << markers.size()
		<< ", camera profile: " << (camera ? (camera->profile.empty() ? "(default)" : camera->profile) : "(none)") << ")" << std::endl;

	if (outMarkers) *outMarkers = std::move(markers);
	if (outCamera) *outCamera = std::move(camera);

	return true;
}
