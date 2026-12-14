#include "PrefabFactory.h"
#include "Application/Factories/ComponentRegistry.h"

#include "Application/Definitions/Prefab/PrefabIO.h"
#include "Application/Components/Core/TransformComponent.h"

namespace
{
	GameObject* CreateImpl(ObjectManager& objectManager, const PrefabDefinition& def,
		const Math::Vector3& position, const Math::Quaternion& rotation, GameObject* parent, bool deferred)
	{
		GameObject* obj = deferred ? objectManager.InstantiateDeferred(def.name) : objectManager.Instantiate(def.name);
		if (!obj) return nullptr;

		TransformComponent* transform = obj->AddComponent<TransformComponent>();
		transform->SetPosition(position);
		transform->SetRotation(rotation);
		transform->SetScale(def.scale);

		PrefabFactory::AddComponents(objectManager, *obj, def.components, parent);

		for (const PrefabDefinition& child : def.children) {
			CreateImpl(objectManager, child, child.pos, child.rotation, obj, deferred);
		}
		return obj;
	}
}

GameObject* PrefabFactory::Create(ObjectManager& objectManager, const PrefabDefinition& def)
{
	return CreateImpl(objectManager, def, def.pos, def.rotation, nullptr, false);
}

GameObject* PrefabFactory::Create(ObjectManager& objectManager, const PrefabDefinition& def, const Math::Vector3& position)
{
	return CreateImpl(objectManager, def, position, def.rotation, nullptr, false);
}

GameObject* PrefabFactory::CreateDeferred(ObjectManager& objectManager, const PrefabDefinition& def,
	const Math::Vector3& position, const Math::Quaternion& rotation)
{
	return CreateImpl(objectManager, def, position, rotation, nullptr, true);
}

bool PrefabFactory::AddComponents(ObjectManager& objectManager, GameObject& obj,
	const std::vector<ComponentEntry>& components, GameObject* parent)
{
	BuildContext ctx{ objectManager, obj, parent };
	bool ok = true;

	for (const ComponentEntry& entry : components) {
		try {
			ComponentRegistry::Instance().Build(ctx, entry);
		}
		catch (const std::exception& e) {
			OutputDebugStringA(("PrefabFactory: " + obj.GetName() + " / " + entry.type + ": " + e.what() + "\n").c_str());
			ok = false;
		}
	}
	return ok;
}

bool PrefabFactory::LoadFromFile(const std::string& path, PrefabDefinition& out)
{
	return LoadPrefabFile(path, out);
}
