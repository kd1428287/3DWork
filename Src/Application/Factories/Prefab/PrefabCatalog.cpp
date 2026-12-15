#include "PrefabCatalog.h"
#include "Application/Definitions/Prefab/PrefabIO.h"

PrefabCatalog::PrefabCatalog(const std::string& libraryPath)
{
	if (!LoadPrefabLibrary(libraryPath, definitions_)) {
		OutputDebugStringA(("PrefabCatalog: failed to load " + libraryPath + "\n").c_str());
	}
}

bool PrefabCatalog::Contains(const std::string& id) const
{
	return definitions_.find(id) != definitions_.end();
}

const PrefabDefinition* PrefabCatalog::Find(const std::string& id) const
{
	const auto it = definitions_.find(id);
	return it != definitions_.end() ? &it->second : nullptr;
}
