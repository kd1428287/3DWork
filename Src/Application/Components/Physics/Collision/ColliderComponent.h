
#pragma once

#include "Application/Systems/Collision/CollisionMath.h"
#include "Application/Definitions/Physics/ColliderCategory.h"
#include "Application/Definitions/Physics/TriangleMeshData.h"
#include "Application/Definitions/Physics/ColliderLayerMatrix.h"

// ============================================================
// 当たり判定の形状を持つコンポーネント。判定はCollisionSystem/RaycastSystemが行う。
//
// コンポーネントは型ごとに1つなので、複数の判定は名前付きの
// 形状(CollisionShapeEntry)としてまとめて持つ。
// Mesh/Polygon同士の判定は非対応。
// ============================================================

enum class ColliderShape
{
	Sphere,
	Box,	// 回転を考慮するOBB。回転が無ければ結果的にAABBと同じ。
	Capsule,// 線分+半径。キャラクターの主判定に使う。
	Mesh,	// KdModelCollision相当。shared_ptr<TriangleMeshData>を参照する。
	Polygon,// KdPolygonCollision相当。頂点配列をこのエントリ自身が持つ。
};

// 三角形の集合で表す形状かどうか。
constexpr bool IsTriangleShape(ColliderShape shape)
{
	return shape == ColliderShape::Mesh || shape == ColliderShape::Polygon;
}

// 当たり判定の用途を表すカテゴリは ColliderCategory.h を参照。


// 1つの当たり判定形状。ColliderComponentが名前付きで複数個保持する。
struct CollisionShapeEntry
{
	std::string name;
	ColliderShape shape = ColliderShape::Sphere;

	// ローカル座標のオフセット。Mesh/Polygonでは使わない。
	Math::Vector3 offset{};

	// Sphereはradiusのみ、BoxはhalfExtentsのみ参照する
	float radius = 0.5f;
	Math::Vector3 halfExtents{ 0.5f, 0.5f, 0.5f };

	// Capsule用の終点(始点はoffset、半径はradius)。ローカル座標。
	Math::Vector3 capsuleEnd{};

	// Mesh用。同じアセットを複数のGameObjectで共有できる。
	std::shared_ptr<TriangleMeshData> meshData;

	// Polygon用。ローカル座標系、周回順、扇形三角形分割(0,i+1,i+2)。
	// KdSquarePolygonの頂点順(ストリップ順)をそのまま渡すと正しく分割されない。
	// 凸多角形が前提。MakeQuadVertices()は周回順で作る。
	std::vector<Math::Vector3> polygonVertices;

	// この形状の種類。複数指定可(例: 坂道はGround|Bump)。
	ColliderCategory categoryMask = ColliderCategory::Bump;

	// この形状が判定したい相手(相手のcategoryMaskとAND)。
	ColliderCategory collideMask = ColliderCategory::All;

	// 互いのcategoryMask/collideMaskが両方合う場合だけ判定する。
	bool CanCollideWith(const CollisionShapeEntry& other) const {
		return Any(collideMask & other.categoryMask)
			&& Any(other.collideMask & categoryMask);
	}

	// true: 押し返しなどの物理応答はせず、重なり検知(イベント)だけ行う。
	bool isTrigger = false;

	// true: 押し返しで動かない側になる(地形・壁など)。
	// AddMesh/AddPolygonでは既定でtrue。
	bool isStatic = false;

	bool enabled = true;

	// true: 重なっている間、毎フレームStay通知を受け取る。
	// 継続ダメージなど必要な形状だけtrueにする。
	bool wantsStayEvent = false;

	// --- Mesh/Polygon用: ローカル三角形へのアクセス -----------------

	size_t GetLocalTriangleCount() const
	{
		if (shape == ColliderShape::Mesh) {
			return meshData ? meshData->triangles.size() : 0;
		}
		if (shape == ColliderShape::Polygon) {
			return (polygonVertices.size() >= 3) ? (polygonVertices.size() - 2) : 0;
		}
		return 0;
	}

	void GetLocalTriangle(size_t index, Math::Vector3& outV0, Math::Vector3& outV1, Math::Vector3& outV2) const
	{
		if (shape == ColliderShape::Mesh) {
			const std::array<uint32_t, 3>& tri = meshData->triangles[index];
			outV0 = meshData->positions[tri[0]];
			outV1 = meshData->positions[tri[1]];
			outV2 = meshData->positions[tri[2]];
			return;
		}
		// Polygon: 扇形三角形分割
		outV0 = polygonVertices[0];
		outV1 = polygonVertices[index + 1];
		outV2 = polygonVertices[index + 2];
	}

	// ローカル座標の境界(ブロードフェーズ用)。Polygonは都度計算する。
	void GetLocalBounds(Math::Vector3& outCenter, float& outRadius) const
	{
		if (shape == ColliderShape::Mesh) {
			outCenter = meshData ? meshData->boundsCenter : Math::Vector3::Zero;
			outRadius = meshData ? meshData->boundsRadius : 0.0f;
			return;
		}

		if (polygonVertices.empty()) {
			outCenter = Math::Vector3::Zero;
			outRadius = 0.0f;
			return;
		}

		Math::Vector3 minP = polygonVertices[0];
		Math::Vector3 maxP = polygonVertices[0];
		for (const Math::Vector3& p : polygonVertices) {
			minP = Math::Vector3::Min(minP, p);
			maxP = Math::Vector3::Max(maxP, p);
		}
		outCenter = (maxP + minP) * 0.5f;

		outRadius = 0.0f;
		for (const Math::Vector3& p : polygonVertices) {
			outRadius = std::max(outRadius, (p - outCenter).Length());
		}
	}

	// --- Mesh/Polygon用: ワールド変換キャッシュ付きの判定本体 -------
	//
	// ワールド行列が前回と同じなら再変換を省く。
	// キャッシュはmutableなのでconst参照のまま呼べる。

	CollisionMath::OverlapResult TestTriangleVsSphere(
		const Math::Matrix& worldMatrix, const Math::Vector3& sphereCenter, float radius) const
	{
		RefreshTriangleWorldCacheIfNeeded(worldMatrix);

		CollisionMath::OverlapResult result;

		const CollisionMath::OverlapResult broad =
			CollisionMath::SphereVsSphere(sphereCenter, radius, cachedWorldBoundsCenter_, cachedWorldBoundsRadius_);
		if (!broad.hit) return result;

		Math::Vector3 pushedCenter = sphereCenter;
		Math::Vector3 lastHitPos;
		bool isHit = false;

		for (const auto& tri : cachedWorldTriangles_) {
			const CollisionMath::OverlapResult faceResult =
				CollisionMath::SphereVsTriangle(pushedCenter, radius, tri[0], tri[1], tri[2]);
			if (!faceResult.hit) continue;

			isHit = true;
			lastHitPos = faceResult.hitPos;
			pushedCenter += faceResult.hitNormal * faceResult.overlapDistance;
		}

		if (!isHit) return result;

		const Math::Vector3 totalPush = pushedCenter - sphereCenter;
		const float totalPushLen = totalPush.Length();

		result.hit = true;
		result.hitPos = lastHitPos;
		result.overlapDistance = totalPushLen;
		result.hitNormal = (totalPushLen > 1e-6f) ? (totalPush / totalPushLen) : Math::Vector3::Up;
		return result;
	}

	CollisionMath::OverlapResult TestTriangleVsOBB(
		const Math::Matrix& worldMatrix, const CollisionMath::OrientedBox& box) const
	{
		RefreshTriangleWorldCacheIfNeeded(worldMatrix);

		CollisionMath::OverlapResult result;

		const float boxBoundingRadius = box.halfExtents.Length();
		const CollisionMath::OverlapResult broad =
			CollisionMath::SphereVsSphere(box.center, boxBoundingRadius, cachedWorldBoundsCenter_, cachedWorldBoundsRadius_);
		if (!broad.hit) return result;

		CollisionMath::OrientedBox pushedBox = box;
		Math::Vector3 lastHitPos;
		bool isHit = false;

		for (const auto& tri : cachedWorldTriangles_) {
			const CollisionMath::OverlapResult faceResult =
				CollisionMath::OBBVsTriangle(pushedBox, tri[0], tri[1], tri[2]);
			if (!faceResult.hit) continue;

			isHit = true;
			lastHitPos = faceResult.hitPos;
			pushedBox.center += faceResult.hitNormal * faceResult.overlapDistance;
		}

		if (!isHit) return result;

		const Math::Vector3 totalPush = pushedBox.center - box.center;
		const float totalPushLen = totalPush.Length();

		result.hit = true;
		result.hitPos = lastHitPos;
		result.overlapDistance = totalPushLen;
		result.hitNormal = (totalPushLen > 1e-6f) ? (totalPush / totalPushLen) : Math::Vector3::Up;
		return result;
	}

	CollisionMath::OverlapResult TestTriangleVsCapsule(
		const Math::Matrix& worldMatrix, const CollisionMath::Capsule& capsule) const
	{
		RefreshTriangleWorldCacheIfNeeded(worldMatrix);

		CollisionMath::OverlapResult result;

		// ブロードフェーズ: カプセル全体を包む球で先に足切りする。
		const Math::Vector3 capsuleMid = (capsule.start + capsule.end) * 0.5f;
		const float capsuleBoundingRadius = (capsule.end - capsule.start).Length() * 0.5f + capsule.radius;
		const CollisionMath::OverlapResult broad =
			CollisionMath::SphereVsSphere(capsuleMid, capsuleBoundingRadius, cachedWorldBoundsCenter_, cachedWorldBoundsRadius_);
		if (!broad.hit) return result;

		CollisionMath::Capsule pushedCapsule = capsule;
		Math::Vector3 lastHitPos;
		bool isHit = false;

		for (const auto& tri : cachedWorldTriangles_) {
			const CollisionMath::OverlapResult faceResult =
				CollisionMath::CapsuleVsTriangle(pushedCapsule, tri[0], tri[1], tri[2]);
			if (!faceResult.hit) continue;

			isHit = true;
			lastHitPos = faceResult.hitPos;
			const Math::Vector3 push = faceResult.hitNormal * faceResult.overlapDistance;
			pushedCapsule.start += push;
			pushedCapsule.end += push;
		}

		if (!isHit) return result;

		const Math::Vector3 totalPush = pushedCapsule.start - capsule.start;
		const float totalPushLen = totalPush.Length();

		result.hit = true;
		result.hitPos = lastHitPos;
		result.overlapDistance = totalPushLen;
		result.hitNormal = (totalPushLen > 1e-6f) ? (totalPush / totalPushLen) : Math::Vector3::Up;
		return result;
	}

	CollisionMath::RayHitResult TestTriangleVsRay(
		const Math::Matrix& worldMatrix, const Math::Vector3& origin, const Math::Vector3& direction, float range) const
	{
		RefreshTriangleWorldCacheIfNeeded(worldMatrix);

		CollisionMath::RayHitResult result;

		const CollisionMath::RayHitResult broad =
			CollisionMath::RayVsSphere(origin, direction, range, cachedWorldBoundsCenter_, cachedWorldBoundsRadius_);
		if (!broad.hit) return result;

		float closestDist = range;
		bool isHit = false;

		for (const auto& tri : cachedWorldTriangles_) {
			const CollisionMath::RayHitResult faceResult =
				CollisionMath::RayVsTriangle(origin, direction, closestDist, tri[0], tri[1], tri[2]);
			if (!faceResult.hit) continue;

			isHit = true;
			closestDist = faceResult.distance;
			result = faceResult;
		}

		return isHit ? result : CollisionMath::RayHitResult{};
	}

private:
	void RefreshTriangleWorldCacheIfNeeded(const Math::Matrix& worldMatrix) const
	{
		if (hasCache_ && worldMatrix == cachedMatrix_) return;

		const size_t triCount = GetLocalTriangleCount();
		cachedWorldTriangles_.resize(triCount);
		for (size_t i = 0; i < triCount; ++i) {
			Math::Vector3 lv0, lv1, lv2;
			GetLocalTriangle(i, lv0, lv1, lv2);

			cachedWorldTriangles_[i][0] = Math::Vector3::Transform(lv0, worldMatrix);
			cachedWorldTriangles_[i][1] = Math::Vector3::Transform(lv1, worldMatrix);
			cachedWorldTriangles_[i][2] = Math::Vector3::Transform(lv2, worldMatrix);
		}

		Math::Vector3 localBoundsCenter;
		float localBoundsRadius;
		GetLocalBounds(localBoundsCenter, localBoundsRadius);

		Math::Vector3 scale;
		Math::Quaternion rotation;
		Math::Vector3 translation;
		// Decompose()が非constなのでコピーしてから呼ぶ。
		Math::Matrix worldMatrixMutable = worldMatrix;
		worldMatrixMutable.Decompose(scale, rotation, translation);
		const float maxScale = std::max({ std::abs(scale.x), std::abs(scale.y), std::abs(scale.z) });

		cachedWorldBoundsCenter_ = Math::Vector3::Transform(localBoundsCenter, worldMatrix);
		cachedWorldBoundsRadius_ = localBoundsRadius * maxScale;

		cachedMatrix_ = worldMatrix;
		hasCache_ = true;
	}

	mutable std::vector<std::array<Math::Vector3, 3>> cachedWorldTriangles_;
	mutable Math::Vector3	cachedWorldBoundsCenter_{};
	mutable float			cachedWorldBoundsRadius_ = 0.0f;
	mutable Math::Matrix	cachedMatrix_ = Math::Matrix::Identity;
	mutable bool			hasCache_ = false;
};

class ColliderComponent : public ComponentBase
{
public:
	explicit ColliderComponent(GameObject* owner) : ComponentBase(owner) {}

	void Awake() override {
		transform_ = GetOwner()->GetComponent<TransformComponent>();
		if (transform_ == nullptr) {
			std::printf(
				"[ColliderComponent] warning: %s has no TransformComponent\n",
				GetOwner()->GetName().c_str());
		}
	}

	// --- 形状の登録/削除 ------------------------------------------------

	CollisionShapeEntry& AddSphere(std::string_view name, float radius,
		const Math::Vector3& offset = {}, ColliderCategory category = ColliderCategory::Bump,
		ColliderCategory collideMask = ColliderCategory::UseMatrixDefault) {
		CollisionShapeEntry entry;
		entry.name = name;
		entry.shape = ColliderShape::Sphere;
		entry.radius = radius;
		entry.offset = offset;
		entry.categoryMask = category;
		entry.collideMask = ResolveCollideMask(category, collideMask);
		return AddOrReplace(std::move(entry));
	}

	// 回転を考慮するBox(OBB)を登録する。
	CollisionShapeEntry& AddBox(std::string_view name, const Math::Vector3& halfExtents,
		const Math::Vector3& offset = {}, ColliderCategory category = ColliderCategory::Bump,
		ColliderCategory collideMask = ColliderCategory::UseMatrixDefault) {
		CollisionShapeEntry entry;
		entry.name = name;
		entry.shape = ColliderShape::Box;
		entry.halfExtents = halfExtents;
		entry.offset = offset;
		entry.categoryMask = category;
		entry.collideMask = ResolveCollideMask(category, collideMask);
		return AddOrReplace(std::move(entry));
	}

	// Capsuleを登録する。始点と終点をローカル座標で指定する。
	CollisionShapeEntry& AddCapsule(std::string_view name, float radius,
		const Math::Vector3& localStart, const Math::Vector3& localEnd,
		ColliderCategory category = ColliderCategory::Bump,
		ColliderCategory collideMask = ColliderCategory::UseMatrixDefault) {
		CollisionShapeEntry entry;
		entry.name = name;
		entry.shape = ColliderShape::Capsule;
		entry.radius = radius;
		entry.offset = localStart;
		entry.capsuleEnd = localEnd;
		entry.categoryMask = category;
		entry.collideMask = ResolveCollideMask(category, collideMask);
		return AddOrReplace(std::move(entry));
	}

	// キャラクター向けの簡易版。原点を中心に縦向きのカプセルを作る。
	// heightは半球を含む全高。
	CollisionShapeEntry& AddCapsule(std::string_view name, float height, float radius,
		ColliderCategory category = ColliderCategory::Bump,
		ColliderCategory collideMask = ColliderCategory::UseMatrixDefault) {
		const float cylinderHalfLength = std::max(0.0f, height * 0.5f - radius);
		const Math::Vector3 localStart(0.0f, -cylinderHalfLength, 0.0f);
		const Math::Vector3 localEnd(0.0f, cylinderHalfLength, 0.0f);
		return AddCapsule(name, radius, localStart, localEnd, category, collideMask);
	}

	// メッシュ判定を登録する。地形向けの設定が既定(必要なら戻り値で変更)。
	CollisionShapeEntry& AddMesh(std::string_view name, const std::shared_ptr<TriangleMeshData>& data,
		ColliderCategory category = ColliderCategory::Ground,
		ColliderCategory collideMask = ColliderCategory::UseMatrixDefault) {
		CollisionShapeEntry entry;
		entry.name = name;
		entry.shape = ColliderShape::Mesh;
		entry.meshData = data;
		entry.categoryMask = category;
		entry.collideMask = ResolveCollideMask(category, collideMask);
		entry.isStatic = true;
		return AddOrReplace(std::move(entry));
	}

	// 単一の凸多角形単位の精密な当たり判定(KdPolygonCollision相当)を
	// 登録する。頂点は周回順、3点以上(SetQuad系のヘルパーはMakeQuadVertices参照)。
	CollisionShapeEntry& AddPolygon(std::string_view name, std::vector<Math::Vector3> localVertices,
		ColliderCategory category = ColliderCategory::Ground,
		ColliderCategory collideMask = ColliderCategory::UseMatrixDefault) {
		CollisionShapeEntry entry;
		entry.name = name;
		entry.shape = ColliderShape::Polygon;
		entry.polygonVertices = std::move(localVertices);
		entry.categoryMask = category;
		entry.collideMask = ResolveCollideMask(category, collideMask);
		entry.isStatic = true;
		return AddOrReplace(std::move(entry));
	}

	// XY平面の四角形(原点中心)の頂点を周回順で作る。
	static std::vector<Math::Vector3> MakeQuadVertices(float width, float height) {
		const float halfX = width * 0.5f;
		const float halfY = height * 0.5f;
		return {
			Math::Vector3(-halfX, -halfY, 0.0f),
			Math::Vector3(halfX, -halfY, 0.0f),
			Math::Vector3(halfX,  halfY, 0.0f),
			Math::Vector3(-halfX,  halfY, 0.0f),
		};
	}

	void RemoveShape(std::string_view name) {
		shapes_.erase(
			std::remove_if(shapes_.begin(), shapes_.end(),
				[&](const CollisionShapeEntry& e) { return e.name == name; }),
			shapes_.end());
	}

	void SetShapeEnabled(std::string_view name, bool enabled) {
		if (CollisionShapeEntry* entry = FindShape(name)) {
			entry->enabled = enabled;
		}
	}

	// true: 押し返しをせず、重なりの検知(イベント)だけにする。
	void SetShapeIsTrigger(std::string_view name, bool isTrigger) {
		if (CollisionShapeEntry* entry = FindShape(name)) {
			entry->isTrigger = isTrigger;
		}
	}

	// true: 押し返しの対象から自分を除外する(地形・壁など、押されても
	// 動かないものにする)。詳細はCollisionShapeEntry::isStaticのコメント参照。
	void SetShapeIsStatic(std::string_view name, bool isStatic) {
		if (CollisionShapeEntry* entry = FindShape(name)) {
			entry->isStatic = isStatic;
		}
	}

	// true: 重なっている間、毎フレームStay通知を受け取る。
	void SetShapeWantsStayEvent(std::string_view name, bool wantsStayEvent) {
		if (CollisionShapeEntry* entry = FindShape(name)) {
			entry->wantsStayEvent = wantsStayEvent;
		}
	}

	CollisionShapeEntry* FindShape(std::string_view name) {
		auto it = std::find_if(shapes_.begin(), shapes_.end(),
			[&](const CollisionShapeEntry& e) { return e.name == name; });
		return (it != shapes_.end()) ? &(*it) : nullptr;
	}
	const CollisionShapeEntry* FindShape(std::string_view name) const {
		auto it = std::find_if(shapes_.begin(), shapes_.end(),
			[&](const CollisionShapeEntry& e) { return e.name == name; });
		return (it != shapes_.end()) ? &(*it) : nullptr;
	}

	const std::vector<CollisionShapeEntry>& GetShapes() const { return shapes_; }

	// 胴体として扱う形状を名前で指定する。存在しない/Capsuleでなければfalse。
	bool SetBodyShape(std::string_view name) {
		const CollisionShapeEntry* entry = FindShape(name);
		if (entry == nullptr || entry->shape != ColliderShape::Capsule) { return false; }
		bodyShapeName_ = name;
		return true;
	}

	// 胴体形状。未指定、または削除済みならnullptr。
	const CollisionShapeEntry* FindBodyShape() const {
		return bodyShapeName_.empty() ? nullptr : FindShape(bodyShapeName_);
	}

	// --- 参照 --------------------------------------------------------

	Math::Vector3 GetWorldPosition() const {
		return transform_ ? transform_->GetPosition() : Math::Vector3::Zero;
	}

	// Mesh/Polygon形状のワールド変換に使う、オーナーのワールド行列。
	Math::Matrix GetWorldMatrix() const {
		return transform_ ? transform_->GetWorldMatrix() : Math::Matrix::Identity;
	}

	// 指定した形状のワールド座標の中心。
	Math::Vector3 GetShapeWorldCenter(const CollisionShapeEntry& entry) const {
		if (transform_ == nullptr) { return entry.offset; }
		return Math::Vector3::Transform(entry.offset, transform_->GetWorldMatrix());
	}

	// Sphereのワールド半径。不均一スケールは最大値を使い、大きめに見積もる。
	float GetShapeWorldRadius(const CollisionShapeEntry& entry) const {
		if (transform_ == nullptr) { return entry.radius; }

		Math::Vector3 scale;
		Math::Quaternion rotation;
		Math::Vector3 translation;
		transform_->GetWorldMatrix().Decompose(scale, rotation, translation);

		const float maxScale = std::max({ std::abs(scale.x), std::abs(scale.y), std::abs(scale.z) });
		return entry.radius * maxScale;
	}

	// BoxのワールドOBB。スケールは軸ごとに掛ける。
	CollisionMath::OrientedBox GetShapeWorldOBB(const CollisionShapeEntry& entry) const {
		CollisionMath::OrientedBox box;
		box.halfExtents = entry.halfExtents;

		if (transform_ == nullptr) {
			box.center = entry.offset;
			return box;
		}

		Math::Vector3 scale;
		Math::Quaternion rotation;
		Math::Vector3 translation;
		transform_->GetWorldMatrix().Decompose(scale, rotation, translation);

		box.center = Math::Vector3::Transform(entry.offset, transform_->GetWorldMatrix());
		box.orientation = rotation;
		box.halfExtents = Math::Vector3(
			entry.halfExtents.x * std::abs(scale.x),
			entry.halfExtents.y * std::abs(scale.y),
			entry.halfExtents.z * std::abs(scale.z));
		return box;
	}

	// Capsuleのワールド空間での線分+半径。半径はSphereと同じくmaxスケールで近似。
	CollisionMath::Capsule GetShapeWorldCapsule(const CollisionShapeEntry& entry) const {
		CollisionMath::Capsule capsule;
		capsule.radius = GetShapeWorldRadius(entry);

		if (transform_ == nullptr) {
			capsule.start = entry.offset;
			capsule.end = entry.capsuleEnd;
			return capsule;
		}

		const Math::Matrix& worldMatrix = transform_->GetWorldMatrix();
		capsule.start = Math::Vector3::Transform(entry.offset, worldMatrix);
		capsule.end = Math::Vector3::Transform(entry.capsuleEnd, worldMatrix);
		return capsule;
	}

	// このフレームの移動が全て確定した後にCollisionSystemから呼ぶ。
	void Translate(const Math::Vector3& delta) {
		if (transform_ != nullptr) {
			transform_->Translate(delta);
		}
	}

	// --- ペア単位の判定除外 ---------------------------------------------
	//
	// 特定の相手だけを判定から外す(発射した弾を発射者に当てない、など)。
	// 指定はGameObject単位。
	void IgnoreCollisionWith(GameObject* other) { ignoreList_.insert(other); }
	void StopIgnoringCollisionWith(GameObject* other) { ignoreList_.erase(other); }
	bool IsIgnoring(GameObject* other) const { return ignoreList_.count(other) > 0; }

private:
	CollisionShapeEntry& AddOrReplace(CollisionShapeEntry&& entry) {
		if (CollisionShapeEntry* existing = FindShape(entry.name)) {
			*existing = std::move(entry);
			return *existing;
		}
		shapes_.push_back(std::move(entry));
		return shapes_.back();
	}

	// collideMaskが省略時の目印(UseMatrixDefault)のままなら
	// ColliderLayerMatrixから解決し、明示的に指定されていればそのまま使う。
	static ColliderCategory ResolveCollideMask(ColliderCategory category, ColliderCategory collideMask) {
		if (collideMask == ColliderCategory::UseMatrixDefault) {
			return ColliderLayerMatrix::Instance().GetDefaultMask(category);
		}
		return collideMask;
	}

	TransformComponent* transform_ = nullptr;
	std::vector<CollisionShapeEntry> shapes_;

	// 胴体として扱う形状の名前(空なら未指定)。実体ではなく名前で持つのは、
	// shapes_の再確保でポインタが無効になるのを避けるため。
	std::string bodyShapeName_;

	// IsIgnoring()は毎フレームCollisionSystem::Update()のペアループから
	// 呼ばれるため、std::vectorの線形探索ではなくunordered_setにして
	// O(1)で引けるようにしている。
	std::unordered_set<GameObject*> ignoreList_;
};
