
#pragma once

#include "CollisionMath.h"
#include "ColliderRegistry.h"
#include "CollisionEventPublisher.h"
#include "CollisionResolver.h"

// ============================================================
// 当たり判定システム。検出 → 押し返し → 通知 の順に処理する。
//
// ・検出中に位置を動かすと判定順で結果が変わるため、押し返しは後でまとめて適用する。
// ・Publish()は同期呼び出しなので、検出中に呼ぶと形状リストが書き換わる恐れがある。
// ・コールバック内での破棄は RequestRemoveComponent() などの予約系APIを使う。
// ・新しいイベント型は Event を継承する。
//
// 未対応: Mesh/Polygon同士の判定、ブロードフェーズ(総当たりO(n^2))、連続衝突検出
// ============================================================
class CollisionSystem {
public:
	// ObjectManager::Update()の後、Flush()の前に呼ぶ。
	// 先にColliderRegistry::Refresh()を済ませておくこと。
	void Update(const ColliderRegistry& registry) {
		const std::vector<ColliderComponent*>& colliders = registry.GetColliders();

		// Stay通知で再判定しないよう、OverlapResultも保持する。
		std::unordered_map<PairKey, CollisionMath::OverlapResult, PairKeyHash> currentOverlaps;
		std::vector<std::pair<PairKey, CollisionMath::OverlapResult>> newlyEntered;

		// --- Phase 1: 検出のみ。位置の変更もコールバックも行わない ---
		for (size_t i = 0; i < colliders.size(); ++i) {
			ColliderComponent* a = colliders[i];
			if (!IsCollidable(a)) continue;

			for (size_t j = i + 1; j < colliders.size(); ++j) {
				ColliderComponent* b = colliders[j];
				if (!IsCollidable(b)) continue;

				// 同じGameObjectに付いている場合、自分同士は判定しない
				if (a->GetOwner() == b->GetOwner()) continue;

				// IgnoreCollisionWithは片方の指定だけで除外する。
				if (a->IsIgnoring(b->GetOwner()) || b->IsIgnoring(a->GetOwner())) continue;

				for (const CollisionShapeEntry& shapeA : a->GetShapes()) {
					if (!shapeA.enabled) continue;

					for (const CollisionShapeEntry& shapeB : b->GetShapes()) {
						if (!shapeB.enabled) continue;
						if (!shapeA.CanCollideWith(shapeB)) continue;

						const CollisionMath::OverlapResult overlap = Overlaps(*a, shapeA, *b, shapeB);
						if (!overlap.hit) continue;

						// 押し返しは両方が非トリガーの場合のみ。
						if (!shapeA.isTrigger && !shapeB.isTrigger) {
							AddPushContacts(a, shapeA, b, shapeB, overlap, resolver_);
						}

						const PairKey key = MakeKey(a, shapeA, b, shapeB);
						currentOverlaps.emplace(key, overlap);

						// 前フレームまで重なっていなければ「新しく重なった」= Enter
						if (previousOverlaps_.find(key) == previousOverlaps_.end()) {
							newlyEntered.emplace_back(key, overlap);
						}
					}
				}
			}
		}

		// --- Phase 1.5: 押し返しの適用 ---
		resolver_.Resolve();

		// 前フレームは重なっていたが今回は重なりが消えたペア = Exit
		std::vector<PairKey> exitedKeys;
		for (const auto& prevEntry : previousOverlaps_) {
			const PairKey& key = prevEntry.first;
			if (currentOverlaps.find(key) == currentOverlaps.end()) {
				exitedKeys.push_back(key);
			}
		}

		// 前フレームから継続して重なっているペア = Stay
		// (StayはEnterの次のフレームから)
		std::vector<std::pair<PairKey, CollisionMath::OverlapResult>> staying;
		for (const auto& entry : currentOverlaps) {
			const PairKey& key = entry.first;
			if (previousOverlaps_.find(key) == previousOverlaps_.end()) continue; // 今回Enterした分は除外
			staying.emplace_back(entry);
		}

		previousOverlaps_ = std::move(currentOverlaps);

		// --- Phase 2: 通知。検出が完全に終わった後にだけ発行する ---------
		// ハンドラがコライダーを削除・変更する可能性があるので、
		// 発行の直前にハンドルと形状名から引き直す。
		for (auto& entry : newlyEntered) {
			const PairKey& key = entry.first;
			const CollisionMath::OverlapResult& overlap = entry.second;

			ColliderComponent* a = key.first.collider.Resolve();
			ColliderComponent* b = key.second.collider.Resolve();
			if (a == nullptr || b == nullptr) continue;

			const CollisionShapeEntry* shapeA = a->FindShape(key.first.shapeName);
			const CollisionShapeEntry* shapeB = b->FindShape(key.second.shapeName);
			if (shapeA == nullptr || shapeB == nullptr) continue; // 発行前に消された

			CollisionEventPublisher::PublishEnter(a, *shapeA, b, *shapeB, overlap);
		}

		for (const PairKey& key : exitedKeys) {
			ColliderComponent* a = key.first.collider.Resolve();
			ColliderComponent* b = key.second.collider.Resolve();
			if (a == nullptr || b == nullptr) continue;

			const CollisionShapeEntry* shapeA = a->FindShape(key.first.shapeName);
			const CollisionShapeEntry* shapeB = b->FindShape(key.second.shapeName);
			if (shapeA == nullptr || shapeB == nullptr) continue;

			CollisionEventPublisher::PublishExit(a, *shapeA, b, *shapeB);
		}

		// --- Stay通知。どちらかがwantsStayEventの場合だけ発行する ---
		for (auto& entry : staying) {
			const PairKey& key = entry.first;
			const CollisionMath::OverlapResult& overlap = entry.second;

			ColliderComponent* a = key.first.collider.Resolve();
			ColliderComponent* b = key.second.collider.Resolve();
			if (a == nullptr || b == nullptr) continue;

			const CollisionShapeEntry* shapeA = a->FindShape(key.first.shapeName);
			const CollisionShapeEntry* shapeB = b->FindShape(key.second.shapeName);
			if (shapeA == nullptr || shapeB == nullptr) continue;

			if (!shapeA->wantsStayEvent && !shapeB->wantsStayEvent) continue;

			CollisionEventPublisher::PublishStay(a, *shapeA, b, *shapeB, overlap, shapeA->wantsStayEvent, shapeB->wantsStayEvent);
		}
	}

private:
	using ColliderHandle = Handle<ColliderComponent>;

	// 「どのコンポーネントの、どの名前の形状か」を指すキー。
	struct ShapeRef {
		ColliderHandle collider;
		std::string shapeName;

		bool operator==(const ShapeRef& other) const {
			return collider == other.collider && shapeName == other.shapeName;
		}
	};

	struct ShapeRefHash {
		size_t operator()(const ShapeRef& ref) const {
			const size_t h1 = std::hash<ColliderHandle>{}(ref.collider);
			const size_t h2 = std::hash<std::string>{}(ref.shapeName);
			return h1 ^ (h2 << 1);
		}
	};

	using PairKey = std::pair<ShapeRef, ShapeRef>;

	struct PairKeyHash {
		size_t operator()(const PairKey& key) const {
			const size_t h1 = ShapeRefHash{}(key.first);
			const size_t h2 = ShapeRefHash{}(key.second);
			return h1 ^ (h2 << 1);
		}
	};

	static PairKey MakeKey(
		ColliderComponent* colliderA, const CollisionShapeEntry& shapeA,
		ColliderComponent* colliderB, const CollisionShapeEntry& shapeB) {
		// 順序はコンポーネントのポインタ値で正規化する(A-B/B-Aで別キーに
		// ならないようにするため)。この比較は正規化用だけに使い、ハンドル
		// 自体の同一性比較には影響しない(世代番号もそれぞれ保持される)。
		ShapeRef refA{ ColliderHandle(colliderA), shapeA.name };
		ShapeRef refB{ ColliderHandle(colliderB), shapeB.name };
		return (colliderA < colliderB) ? PairKey{ refA, refB } : PairKey{ refB, refA };
	}

	static bool IsCollidable(ColliderComponent* collider) {
		return collider->IsEnabled() && collider->GetOwner()->IsActive();
	}

	// --- 形状ごとの重なり判定 -------------------------------------------
	// 戻り値のhitNormalは常に「shapeAをshapeBから押し出す向き」に揃える。

	static CollisionMath::OverlapResult Overlaps(
		ColliderComponent& a, const CollisionShapeEntry& shapeA,
		ColliderComponent& b, const CollisionShapeEntry& shapeB) {

		const bool aIsTri = IsTriangleShape(shapeA.shape);
		const bool bIsTri = IsTriangleShape(shapeB.shape);

		// Mesh/Polygon同士は非対応(クラス冒頭コメント参照)。
		if (aIsTri && bIsTri) {
			return CollisionMath::OverlapResult{};
		}

		if (aIsTri) {
			// TestTriangleShapeの法線はshapeBを押し出す向きなので反転する。
			CollisionMath::OverlapResult result = TestTriangleShape(a, shapeA, b, shapeB);
			if (result.hit) {
				result.hitNormal = -result.hitNormal;
			}
			return result;
		}
		if (bIsTri) {
			// TestTriangleShape(b, shapeB, a, shapeA)は「shapeAをshapeBから
			// 押し出す向き」をそのまま返すので反転不要。
			return TestTriangleShape(b, shapeB, a, shapeA);
		}

		// ここから先はSphere/Box(OBB)/Capsuleの組み合わせのみ。
		if (shapeA.shape == ColliderShape::Sphere && shapeB.shape == ColliderShape::Sphere) {
			const Math::Vector3 centerA = a.GetShapeWorldCenter(shapeA);
			const Math::Vector3 centerB = b.GetShapeWorldCenter(shapeB);
			return CollisionMath::SphereVsSphere(
				centerA, a.GetShapeWorldRadius(shapeA), centerB, b.GetShapeWorldRadius(shapeB));
		}

		if (shapeA.shape == ColliderShape::Box && shapeB.shape == ColliderShape::Box) {
			return CollisionMath::OBBVsOBB(a.GetShapeWorldOBB(shapeA), b.GetShapeWorldOBB(shapeB));
		}

		if (shapeA.shape == ColliderShape::Capsule && shapeB.shape == ColliderShape::Capsule) {
			return CollisionMath::CapsuleVsCapsule(a.GetShapeWorldCapsule(shapeA), b.GetShapeWorldCapsule(shapeB));
		}

		// Sphere-Box(OBB)の組み合わせ。
		if (shapeA.shape == ColliderShape::Sphere && shapeB.shape == ColliderShape::Box) {
			const Math::Vector3 centerA = a.GetShapeWorldCenter(shapeA);
			return CollisionMath::SphereVsOBB(centerA, a.GetShapeWorldRadius(shapeA), b.GetShapeWorldOBB(shapeB));
		}
		if (shapeA.shape == ColliderShape::Box && shapeB.shape == ColliderShape::Sphere) {
			// SphereVsOBBはsphere視点の法線を返すため、a視点(常に「aをbから
			// 押し出す向き」)に合わせて反転する。
			const Math::Vector3 centerB = b.GetShapeWorldCenter(shapeB);
			CollisionMath::OverlapResult result =
				CollisionMath::SphereVsOBB(centerB, b.GetShapeWorldRadius(shapeB), a.GetShapeWorldOBB(shapeA));
			if (result.hit) result.hitNormal = -result.hitNormal;
			return result;
		}

		// Sphere-Capsuleの組み合わせ。
		if (shapeA.shape == ColliderShape::Sphere && shapeB.shape == ColliderShape::Capsule) {
			const Math::Vector3 centerA = a.GetShapeWorldCenter(shapeA);
			return CollisionMath::SphereVsCapsule(centerA, a.GetShapeWorldRadius(shapeA), b.GetShapeWorldCapsule(shapeB));
		}
		if (shapeA.shape == ColliderShape::Capsule && shapeB.shape == ColliderShape::Sphere) {
			// SphereVsCapsuleはsphere視点の法線を返すため、a視点に合わせて反転する。
			const Math::Vector3 centerB = b.GetShapeWorldCenter(shapeB);
			CollisionMath::OverlapResult result =
				CollisionMath::SphereVsCapsule(centerB, b.GetShapeWorldRadius(shapeB), a.GetShapeWorldCapsule(shapeA));
			if (result.hit) result.hitNormal = -result.hitNormal;
			return result;
		}

		// 残りはBoxとCapsule。CapsuleVsOBBの法線はCapsuleを押し出す向き。
		if (shapeA.shape == ColliderShape::Capsule) {
			return CollisionMath::CapsuleVsOBB(a.GetShapeWorldCapsule(shapeA), b.GetShapeWorldOBB(shapeB));
		}

		// shapeAがBox、shapeBがCapsuleの場合。a視点に合わせて反転する。
		CollisionMath::OverlapResult result =
			CollisionMath::CapsuleVsOBB(b.GetShapeWorldCapsule(shapeB), a.GetShapeWorldOBB(shapeA));
		if (result.hit) {
			result.hitNormal = -result.hitNormal;
		}
		return result;
	}

	// Mesh/Polygonとの判定。
	// hitNormalは「otherShapeをtriShapeから押し出す向き」。
	static CollisionMath::OverlapResult TestTriangleShape(
		ColliderComponent& triOwner, const CollisionShapeEntry& triShape,
		ColliderComponent& other, const CollisionShapeEntry& otherShape) {

		const Math::Matrix triWorldMatrix = triOwner.GetWorldMatrix();

		if (otherShape.shape == ColliderShape::Sphere) {
			const Math::Vector3 center = other.GetShapeWorldCenter(otherShape);
			return triShape.TestTriangleVsSphere(triWorldMatrix, center, other.GetShapeWorldRadius(otherShape));
		}

		if (otherShape.shape == ColliderShape::Capsule) {
			return triShape.TestTriangleVsCapsule(triWorldMatrix, other.GetShapeWorldCapsule(otherShape));
		}

		return triShape.TestTriangleVsOBB(triWorldMatrix, other.GetShapeWorldOBB(otherShape));
	}

	// --- 押し返し(位置補正)の接触情報を組み立てる ------------------------
	// 接触をresolverに登録する(適用はResolve()でまとめて行う)。
	// 質量と回転は考慮しない。
	static void AddPushContacts(
		ColliderComponent* a, const CollisionShapeEntry& shapeA,
		ColliderComponent* b, const CollisionShapeEntry& shapeB,
		const CollisionMath::OverlapResult& overlap,
		CollisionResolver& resolver) {

		if (overlap.overlapDistance <= 0.0f) return;
		if (shapeA.isStatic && shapeB.isStatic) return; // 両方静的なら押し返しようがない

		// overlap.hitNormalは「aをbから押し出す向き」
		Math::Vector3 pushNormal = overlap.hitNormal;

		// 動く物同士は水平に押し合う(相手によじ登るのを防ぐ)。
		// 地形とは縦の押し出しが要るので3Dのまま。
		if (!shapeA.isStatic && !shapeB.isStatic) {
			pushNormal.y = 0.0f;
			const float horizontalLenSq = pushNormal.LengthSquared();

			if (horizontalLenSq < 1e-6f) {
				// 真上/真下の重なりは押し出す向きが決まらないので何もしない。
				return;
			}

			pushNormal /= std::sqrt(horizontalLenSq);

			// 深さは3D法線で測った値なので近似。ずれは次フレーム以降で収束する。
		}

		if (shapeA.isStatic) {
			resolver.AddContact(b, -pushNormal, overlap.overlapDistance);
		}
		else if (shapeB.isStatic) {
			resolver.AddContact(a, pushNormal, overlap.overlapDistance);
		}
		else {
			const float half = overlap.overlapDistance * 0.5f;
			resolver.AddContact(a, pushNormal, half);
			resolver.AddContact(b, -pushNormal, half);
		}
	}

	// 前フレームで重なっていたペア。Enter/Exit/Stayの判定に使う。
	std::unordered_map<PairKey, CollisionMath::OverlapResult, PairKeyHash> previousOverlaps_;

	// 接触はResolve()の最後にクリアされる。確保を減らすため使い回す。
	CollisionResolver resolver_;
};
