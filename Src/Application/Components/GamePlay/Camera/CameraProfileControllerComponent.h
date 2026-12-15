#pragma once
#include <string>
#include "CameraFollowComponent.h"
#include "Application/Definitions/Loaders/CameraProfileLoader.h"
#include "../Character/Enemy/LockOnTargetComponent.h"

// ============================================================
// カメラプロファイル(camera_profiles.json)を読み込み、状況に応じて
// CameraFollowComponentへ適用するコンポーネント。カメラのGameObjectにアタッチする。
//
// どのプロファイルを使うかは、次の優先順位(後のものが優先)で決まる。
//   1. "default"プロファイル                          …… 何も指定が無いとき
//   2. マップが指定するプロファイル(SetMapProfile)    …… 通常時
//   3. ロック対象が指定するプロファイル(lockProfile)  …… ロック中のみ
// 優先されたプロファイルは「丸ごと」使われる(キー単位の合成はしない)。
// つまり、ロック中に対象がlockProfileを持っていれば、マップ側のプロファイルの値は
// ロックが解除されるまで使われない。マップ固有の調整を残したい場合は、
// ボス用プロファイルをマップ用に別名で作り、そのextendsで調整を引き継ぐこと。
//
// 切り替えは、使うプロファイルの名前が変わったときだけApplyProfile()する。
// 値の遷移はCameraFollowComponent側の平滑化に任せるので、切り替わっても視点は飛ばない。
//
// プロファイルを一度も読み込めていない間は何もしない
// (CameraFactory等がsetterで設定した値が、そのまま使われる)。
// ============================================================
class CameraProfileControllerComponent : public ComponentBase {
public:
	explicit CameraProfileControllerComponent(GameObject* owner) : ComponentBase(owner) {}

	void Awake() override {
		follow_ = GetOwner()->GetComponent<CameraFollowComponent>();
	}

	// camera_profiles.jsonを読み込む。失敗時はfalseを返し、読み込み済みのデータは保たれる。
	bool LoadProfiles(const std::string& path) {
		CameraProfileFile loaded;
		if (!CameraProfileLoader::Load(path, loaded)) return false;

		profiles_ = std::move(loaded);
		profilePath_ = path;
		loaded_ = true;
		dirty_ = true; // 内容が変わっている可能性があるので、次のUpdateで必ず適用し直す
		return true;
	}

	// マップが指定するプロファイル名。空なら"default"。
	void SetMapProfile(const std::string& name) {
		if (mapProfileName_ == name) return;
		mapProfileName_ = name;
		dirty_ = true;
	}

	const std::string& GetMapProfileName() const { return mapProfileName_; }
	const std::string& GetProfilePath() const { return profilePath_; }
	const CameraProfileFile& GetProfiles() const { return profiles_; }

	// CameraComponent::PostUpdate(=Followの実行)より前のUpdateフェーズで切り替えるので、
	// 実行順序に依存しない。ロック状態の変化から反映までは最大1フレーム遅れるが、
	// ArmParamsが平滑化されるので見た目には影響しない。
	void Update(float /*deltaTime*/) override {
		if (follow_ == nullptr || !loaded_) return;

		const std::string& lockName = CurrentLockProfileName();
		if (!dirty_ && lockName == appliedLockName_) return;

		const std::string& name = lockName.empty() ? mapProfileName_ : lockName;
		follow_->ApplyProfile(profiles_.GetOrDefault(name));

		appliedLockName_ = lockName; // 未知の名前でも記録する(毎フレーム警告を出さないため)
		dirty_ = false;
	}

private:
	// ロック中の対象が指定しているプロファイル名。ロックしていない/指定が無ければ空。
	const std::string& CurrentLockProfileName() const {
		static const std::string kNone;

		const SceneContext* context = GetOwner()->GetContext();
		if (context == nullptr) return kNone;

		GameObject* target = context->lockedTarget.Resolve();
		if (target == nullptr) return kNone;

		const LockOnTargetComponent* lockOn = target->GetComponent<LockOnTargetComponent>();
		//return lockOn != nullptr ? lockOn->GetLockProfile() : kNone;
	}

	CameraFollowComponent* follow_ = nullptr; // 同一GameObjectの兄弟コンポーネント

	CameraProfileFile profiles_;
	std::string profilePath_;
	bool loaded_ = false;

	std::string mapProfileName_;
	std::string appliedLockName_; // 直近に適用した時点の、ロック対象のプロファイル名
	bool dirty_ = false;
};
