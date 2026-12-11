#pragma once
#include "Application/Components/Core/TransformComponent.h"

// 追従先オブジェクトの位置を取る。追従先が死んでいる(またはTransformが無い)場合はfalse
inline bool ResolveFollowPosition(const Handle<GameObject>& target, Math::Vector3& out)
{
	GameObject* object = target.Resolve();
	if (object == nullptr) { return false; }

	TransformComponent* transform = object->GetComponent<TransformComponent>();
	if (transform == nullptr) { return false; }

	out = transform->GetPosition();
	return true;
}
