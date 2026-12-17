
#pragma once
#include "TwoBoneIK.h"
#include "SkeletonComponent.h"
#include "../../Tags/IAnimationPostProcess.h"

// ============================================================
// TwoBoneIKComponent
//
// 3関節(root-mid-end)のendを目標位置へ近づけるIK。
// SkeletonComponent::PostUpdate()から呼ばれ、行列の再計算はそこでまとめて行う。
//
// 同じGameObjectに複数付ける場合は、型を分けたサブクラスを用意する。
// endの向き(手首の捻りなど)は補正しない。
// ============================================================
class TwoBoneIKComponent : public ComponentBase, public IAnimationPostProcess {
public:
	// rootParentBoneName: rootボーンの親(例: 肩チェーンなら"mixamorig:RightShoulder")。
	//                     rootのローカル回転はこの親から見た相対回転のため必要。
	// rootBoneName/midBoneName/endBoneName: チェーン本体(例: RightArm/RightForeArm/RightHand)。
	TwoBoneIKComponent(GameObject* owner,
		std::string rootParentBoneName, std::string rootBoneName,
		std::string midBoneName, std::string endBoneName)
		: ComponentBase(owner)
		, rootParentBoneName_(std::move(rootParentBoneName))
		, rootBoneName_(std::move(rootBoneName))
		, midBoneName_(std::move(midBoneName))
		, endBoneName_(std::move(endBoneName)) {}

	void Awake() override {
		skeleton_ = GetOwner()->GetComponent<SkeletonComponent>();
		ownerTransform_ = GetOwner()->GetComponent<TransformComponent>();
	}

	// このフレームだけIKを効かせたい時に呼ぶ。毎フレーム呼び続ければ
	// 常時IKになる。呼ばれなかったフレームはFKのポーズがそのまま使われる。
	void SetTarget(const Math::Vector3& worldTarget, const Math::Vector3& poleVector) {
		hasTarget_ = true;
		target_ = worldTarget;
		poleVector_ = poleVector;
	}

	void ClearTarget() { hasTarget_ = false; }

	// SkeletonComponent::PostUpdate()から呼ばれる。ローカル回転を書き込むだけ。
	void SolveIK() override {
		if (!hasTarget_ || skeleton_ == nullptr) return;

		ResolveBonesIfNeeded();
		if (rootParent_ == nullptr || root_ == nullptr || mid_ == nullptr || end_ == nullptr) return;
		KdModelWork::Node* rootParent = rootParent_;
		KdModelWork::Node* root = root_;
		KdModelWork::Node* mid = mid_;
		KdModelWork::Node* end = end_;

		// モデル空間のFKの回転と位置を取得する。オーナーの回転は
		// ローカル回転の計算で相殺されるので合成しない。
		Math::Vector3 dummyScale, dummyPos;
		Math::Quaternion rootParentWorldRot, rootWorldRot, midWorldRot;
		rootParent->m_worldTransform.Decompose(dummyScale, rootParentWorldRot, dummyPos);
		root->m_worldTransform.Decompose(dummyScale, rootWorldRot, dummyPos);
		mid->m_worldTransform.Decompose(dummyScale, midWorldRot, dummyPos);

		Math::Vector3 rootWorldPos, midWorldPos, endWorldPos;
		Math::Quaternion dummyRot;
		root->m_worldTransform.Decompose(dummyScale, dummyRot, rootWorldPos);
		mid->m_worldTransform.Decompose(dummyScale, dummyRot, midWorldPos);
		end->m_worldTransform.Decompose(dummyScale, dummyRot, endWorldPos);

		// targetはワールド空間で渡される想定のため、オーナーのUnscaled行列の
		// 逆行列でモデル空間へ変換する(座標系をrootPos等と揃えるため)。
		Math::Vector3 targetModelSpace = target_;
		Math::Vector3 poleModelSpace = poleVector_;
		if (ownerTransform_ != nullptr) {
			const Math::Matrix inv = ownerTransform_->GetUnscaledMatrix().Invert();
			targetModelSpace = Math::Vector3::Transform(target_, inv);
			poleModelSpace = Math::Vector3::TransformNormal(poleVector_, inv);
		}

		const TwoBoneIK::Result result = TwoBoneIK::Solve(
			rootWorldPos, midWorldPos, endWorldPos,
			rootWorldRot, midWorldRot,
			targetModelSpace, poleModelSpace);

		// ワールド(モデル空間)回転→ローカル回転への変換。
		Math::Quaternion rootParentWorldRotInv;
		rootParentWorldRot.Inverse(rootParentWorldRotInv);
		const Math::Quaternion rootNewLocalRot = rootParentWorldRotInv * result.rootWorldRotation;

		Math::Quaternion rootNewWorldRotInv;
		result.rootWorldRotation.Inverse(rootNewWorldRotInv);
		const Math::Quaternion midNewLocalRot = rootNewWorldRotInv * result.midWorldRotation;

		// 既存のm_localTransformから位置・スケール成分は引き継ぎ、
		// 回転だけを差し替える(IKの対象は回転のみ)。
		Math::Vector3 rootLocalScale, rootLocalPos, midLocalScale, midLocalPos;
		root->m_localTransform.Decompose(rootLocalScale, dummyRot, rootLocalPos);
		mid->m_localTransform.Decompose(midLocalScale, dummyRot, midLocalPos);

		root->m_localTransform =
			Math::Matrix::CreateScale(rootLocalScale)
			* Math::Matrix::CreateFromQuaternion(rootNewLocalRot)
			* Math::Matrix::CreateTranslation(rootLocalPos);
		mid->m_localTransform =
			Math::Matrix::CreateScale(midLocalScale)
			* Math::Matrix::CreateFromQuaternion(midNewLocalRot)
			* Math::Matrix::CreateTranslation(midLocalPos);

		// CalcNodeMatrices()はSkeletonComponent側でまとめて呼ぶ。
	}

private:
	// ボーンの解決は初回のみ。見つからなければ再探索しない。
	void ResolveBonesIfNeeded() {
		if (bonesResolved_) return;

		KdModelWork& model = skeleton_->WorkModel();
		rootParent_ = model.FindWorkNode(rootParentBoneName_);
		root_ = model.FindWorkNode(rootBoneName_);
		mid_ = model.FindWorkNode(midBoneName_);
		end_ = model.FindWorkNode(endBoneName_);
		bonesResolved_ = true;
	}

	SkeletonComponent* skeleton_ = nullptr;
	TransformComponent* ownerTransform_ = nullptr; // 兄弟コンポーネント

	std::string rootParentBoneName_;
	std::string rootBoneName_;
	std::string midBoneName_;
	std::string endBoneName_;

	// 上記4つの名前から一度だけ解決したノードポインタのキャッシュ。
	KdModelWork::Node* rootParent_ = nullptr;
	KdModelWork::Node* root_ = nullptr;
	KdModelWork::Node* mid_ = nullptr;
	KdModelWork::Node* end_ = nullptr;
	bool bonesResolved_ = false;

	bool hasTarget_ = false;
	Math::Vector3 target_;
	Math::Vector3 poleVector_;
};
