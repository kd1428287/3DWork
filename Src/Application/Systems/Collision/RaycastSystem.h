
#pragma once

#include "CollisionMath.h"
#include "Application/Definitions/Physics/ColliderCategory.h"
#include "ColliderRegistry.h"

// ============================================================
// レイキャスト専用のクエリ。
//
// 好きなタイミングでレイを飛ばして結果を受け取る。
// 対象はColliderRegistryのキャッシュなので、
// Refresh()後に追加した形状は同じフレームでは当たらない。
// ============================================================
class RaycastSystem {
public:
	struct Hit {
		GameObject* object = nullptr;
		ColliderComponent* collider = nullptr;
		std::string shapeName;
		CollisionMath::RayHitResult result;
	};

	// rayDirは呼び出し側で正規化しておくこと。
// layerMaskに一致するカテゴリの形状だけを判定対象にする。
// excludeOwnerの形状は無視する(自分のコライダー内から撃つ場合の自己ヒット対策)。
// 複数当たる場合は距離が最も近い1件だけを返す(貫通しない)。
// 当たらなければfalseを返す(outHitは変更しない)。
	static bool RaycastClosest(
		const ColliderRegistry& registry,
		const Math::Vector3& origin, const Math::Vector3& direction, float range,
		ColliderCategory layerMask, Hit& outHit,
		GameObject* excludeOwner = nullptr) {

		bool found = false;
		float closestDistance = range;

		for (ColliderComponent* collider : registry.GetColliders()) {
			if (!IsRaycastable(collider)) continue;
			if (excludeOwner != nullptr && collider->GetOwner() == excludeOwner) continue;

			for (const CollisionShapeEntry& shape : collider->GetShapes()) {
				if (!shape.enabled) continue;
				if (!Any(shape.categoryMask & layerMask)) continue;

				const CollisionMath::RayHitResult result =
					TestShape(collider, shape, origin, direction, closestDistance);

				if (!result.hit || result.distance > closestDistance) continue;

				closestDistance = result.distance;
				outHit = Hit{};
				outHit.object = collider->GetOwner();
				outHit.collider = collider;
				outHit.shapeName = shape.name;
				outHit.result = result;
				found = true;
			}
		}

		return found;
	}

	// 貫通あり: 当たった全ての形状を距離昇順で返す。
	static std::vector<Hit> RaycastAll(
		const ColliderRegistry& registry,
		const Math::Vector3& origin, const Math::Vector3& direction, float range,
		ColliderCategory layerMask) {

		std::vector<Hit> hits;

		for (ColliderComponent* collider : registry.GetColliders()) {
			if (!IsRaycastable(collider)) continue;

			for (const CollisionShapeEntry& shape : collider->GetShapes()) {
				if (!shape.enabled) continue;
				if (!Any(shape.categoryMask & layerMask)) continue;

				const CollisionMath::RayHitResult result =
					TestShape(collider, shape, origin, direction, range);

				if (!result.hit) continue;

				Hit hit;
				hit.object = collider->GetOwner();
				hit.collider = collider;
				hit.shapeName = shape.name;
				hit.result = result;
				hits.push_back(std::move(hit));
			}
		}

		std::sort(hits.begin(), hits.end(),
			[](const Hit& a, const Hit& b) { return a.result.distance < b.result.distance; });

		return hits;
	}

	// --- スフィアキャスト(半径を持つ掃引球としての判定) -----------------
	//
	// Sphere/Capsuleは半径を足すだけで正確に判定できる。
	// Boxは角を丸めずに膨らませる近似(実際より大きい側の誤差)。
	// TODO: Mesh/Polygonは半径を考慮しない通常のレイになる(角をすり抜けることがある)。
	static bool SphereCastClosest(
		const ColliderRegistry& registry,
		const Math::Vector3& origin, const Math::Vector3& direction, float range,
		float sweepRadius,
		ColliderCategory layerMask, Hit& outHit,
		GameObject* excludeOwner = nullptr) {

		bool found = false;
		float closestDistance = range;

		for (ColliderComponent* collider : registry.GetColliders()) {
			if (!IsRaycastable(collider)) continue;
			if (excludeOwner != nullptr && collider->GetOwner() == excludeOwner) continue;

			for (const CollisionShapeEntry& shape : collider->GetShapes()) {
				if (!shape.enabled) continue;
				if (!Any(shape.categoryMask & layerMask)) continue;

				const CollisionMath::RayHitResult result =
					TestShapeSwept(collider, shape, origin, direction, closestDistance, sweepRadius);

				if (!result.hit || result.distance > closestDistance) continue;

				closestDistance = result.distance;
				outHit = Hit{};
				outHit.object = collider->GetOwner();
				outHit.collider = collider;
				outHit.shapeName = shape.name;
				outHit.result = result;
				found = true;
			}
		}

		return found;
	}

private:

	static CollisionMath::RayHitResult TestShapeSwept(
		ColliderComponent* collider, const CollisionShapeEntry& shape,
		const Math::Vector3& origin, const Math::Vector3& direction, float range,
		float sweepRadius) {

		if (shape.shape == ColliderShape::Sphere) {
			const Math::Vector3 center = collider->GetShapeWorldCenter(shape);
			const float radius = collider->GetShapeWorldRadius(shape) + sweepRadius;
			return CollisionMath::RayVsSphere(origin, direction, range, center, radius);
		}

		if (shape.shape == ColliderShape::Box) {
			CollisionMath::OrientedBox box = collider->GetShapeWorldOBB(shape);
			box.halfExtents += Math::Vector3(sweepRadius, sweepRadius, sweepRadius); // 角が立ったままの安全側近似
			return CollisionMath::RayVsOBB(origin, direction, range, box);
		}

		if (shape.shape == ColliderShape::Capsule) {
			CollisionMath::Capsule capsule = collider->GetShapeWorldCapsule(shape);
			capsule.radius += sweepRadius;
			return CollisionMath::RayVsCapsule(origin, direction, range, capsule);
		}

		// Mesh/Polygon: 上記コメントの通り未対応。半径を考慮しない
		// 通常のレイにフォールバックする。
		return shape.TestTriangleVsRay(collider->GetWorldMatrix(), origin, direction, range);
	}

	static bool IsRaycastable(ColliderComponent* collider) {
		return collider->IsEnabled() && collider->GetOwner()->IsActive();
	}

	static CollisionMath::RayHitResult TestShape(
		ColliderComponent* collider, const CollisionShapeEntry& shape,
		const Math::Vector3& origin, const Math::Vector3& direction, float range) {

		if (shape.shape == ColliderShape::Sphere) {
			const Math::Vector3 center = collider->GetShapeWorldCenter(shape);
			const float radius = collider->GetShapeWorldRadius(shape);
			return CollisionMath::RayVsSphere(origin, direction, range, center, radius);
		}

		if (shape.shape == ColliderShape::Box) {
			const CollisionMath::OrientedBox box = collider->GetShapeWorldOBB(shape);
			return CollisionMath::RayVsOBB(origin, direction, range, box);
		}

		if (shape.shape == ColliderShape::Capsule) {
			return CollisionMath::RayVsCapsule(origin, direction, range, collider->GetShapeWorldCapsule(shape));
		}

		// Mesh/Polygon: ワールド行列は形状エントリ自身のキャッシュに委ねる。
		return shape.TestTriangleVsRay(collider->GetWorldMatrix(), origin, direction, range);
	}
};
