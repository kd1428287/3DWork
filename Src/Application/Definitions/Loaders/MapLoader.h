#pragma once
#include "Application/Definitions/Map/SpawnMarker.h"

class ObjectManager;
class TerrainFactory;

class MapLoader
{
public:
	bool LoadMapFromJson(const std::string& jsonFilePath,
		ObjectManager& objectManager,
		TerrainFactory& terrainFactory,
		std::vector<SpawnMarkerDef>* outMarkers = nullptr);
};
