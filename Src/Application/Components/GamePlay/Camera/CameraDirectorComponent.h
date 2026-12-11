#pragma once
#include <cstdint>
#include <memory>
#include <vector>
#include "CameraTypes.h"

// ============================================================
// イベントカメラ等の「特殊な制御された挙動」を受け入れる仕組み。
// ※ 今回のスコープは仕組みのみ。具体的なコントローラ(カットシーン用の
//    軌道、ボス登場演出等)は含まない。検証用にFixedPoseCameraController.hがある。
//
// 使い方:
//   1. ICameraControllerを実装する(Evaluateで毎フレームの姿勢を返す)
//   2. CameraRequestを作ってDirector->Push()する(戻り値のIDを控える)
//   3. 終わったらRelease(id)するか、Evaluateでfalseを返す
//
// 動作:
//   ・通常カメラ(Follow→Collision)の出力を入力として受け、リクエストが
//     無ければ完全にそのまま素通しする(既存挙動への影響なし)。
//   ・複数リクエストは優先度のスタックで管理する。最高優先度のものだけが有効で、
//     同優先度なら後から積んだものが勝つ。有効でないリクエストは一時停止
//     (Evaluateは呼ばれない)し、解放されるまで残る。
//   ・有効なリクエストが切り替わる瞬間に「直前の最終出力」をスナップショットし、
//     そこから新しい出力へブレンドする。ブレンド中に再度切り替わっても
//     スナップショットから繋ぐので、姿勢は飛ばない。
//   ・通常カメラは止めない(Followは動き続ける)ので、ブレンドの戻り先は常に最新。
//   ・Collisionはコントローラの出力には掛けない(作り込まれたパスを信頼する)。
// ============================================================

struct CameraContext {
	const CameraPose& rigPose; // 通常カメラの今フレームの姿勢(戻り先)
	float dt;                  // カメラ用の時間(通常はunscaled、停止中は0)
	float unscaledDt;
	float scaledDt;
	const SceneContext* scene;
};

class ICameraController {
public:
	virtual ~ICameraController() = default;

	// このコントローラが有効になった最初のフレームで1度呼ばれる。
	virtual void OnEnter(const CameraContext&) {}

	// 毎フレームの姿勢を返す。
	// falseを返すと「終了」を意味する。そのフレームのoutは最終姿勢として
	// 採用され(姿勢が飛ばない)、リクエストは自動で解放される。
	virtual bool Evaluate(const CameraContext& ctx, CameraPose& out) = 0;

	// リクエストが解放された後、次のフレームで1度呼ばれる。
	virtual void OnExit(const CameraContext&) {}
};

struct CameraBlendSpec {
	float duration = 0.4f; // 0で瞬時に切り替える
	CameraEase ease = CameraEase::SmoothStep;
};

using CameraRequestId = uint32_t;
constexpr CameraRequestId kInvalidCameraRequestId = 0;

struct CameraRequest {
	std::shared_ptr<ICameraController> controller;
	int priority = 0;

	CameraBlendSpec blendIn;   // 通常カメラ→このコントローラ
	CameraBlendSpec blendOut;  // このコントローラ→通常カメラ

	bool allowShake = true;         // falseだと、このコントローラ中はシェイクを止める
	bool blockCameraInput = true;   // trueだと、通常カメラの視点/ズーム入力を止める
	bool inheritAimOnExit = false;  // trueだと、終了時に通常カメラの向きを最終姿勢へ合わせる(振り戻し防止)

	// 持ち主のGameObjectが破棄されたら自動で解放する(任意)。
	Handle<GameObject> lifetimeOwner;
	bool hasLifetimeOwner = false;
	void BindLifetime(Handle<GameObject> owner) {
		lifetimeOwner = owner;
		hasLifetimeOwner = true;
	}
};

class CameraDirectorComponent : public ComponentBase {
public:
	explicit CameraDirectorComponent(GameObject* owner) : ComponentBase(owner) {}

	// リクエストを積む。controllerが空なら無効(kInvalidCameraRequestId)。
	CameraRequestId Push(CameraRequest request) {
		if (!request.controller) return kInvalidCameraRequestId;

		Entry entry;
		entry.id = nextId_++;
		entry.request = std::move(request);
		entries_.push_back(std::move(entry));
		return entries_.back().id;
	}

	// リクエストを解放する(OnExitは次のResolveで呼ばれる)。無効なIDは無視する。
	void Release(CameraRequestId id) {
		for (auto it = entries_.begin(); it != entries_.end(); ++it) {
			if (it->id != id) continue;
			Retired retired;
			retired.id = it->id;
			retired.entered = it->entered;
			retired.request = std::move(it->request);
			retired_.push_back(std::move(retired));
			entries_.erase(it);
			return;
		}
	}

	// 何らかのリクエストが積まれている(通常カメラが上書きされ得る)状態か
	bool IsOverridden() const { return !entries_.empty(); }

	// 有効なリクエストが通常カメラの入力を止めているか
	bool IsInputBlocked() const {
		const int top = FindTopIndex();
		return top >= 0 && entries_[top].request.blockCameraInput;
	}

	// 今フレームのシェイク適用度(0..1)
	float GetShakeWeight() const { return shakeWeight_; }

	// inheritAimOnExitなリクエストが終わった直後に1度だけtrueを返し、
	// 通常カメラの向きを合わせるべき姿勢(終了直前の最終出力)を渡す。
	bool TryConsumeAdoptPose(CameraPose& out) {
		if (!adoptValid_) return false;
		out = adoptPose_;
		adoptValid_ = false;
		return true;
	}

	// CameraComponent::PostUpdate()から、通常カメラの姿勢(pose)を渡して呼ばれる。
	// poseは最終姿勢(シェイク前)で上書きされる。
	void Resolve(CameraPose& pose, const CameraContext& ctx) {
		ReleaseExpired();
		FlushRetired(ctx);

		const int topIndex = FindTopIndex();
		const CameraRequestId topId = (topIndex >= 0) ? entries_[topIndex].id : kInvalidCameraRequestId;

		// リクエストが何も無く、ブレンドも終わっている: 完全に素通し
		if (topId == kInvalidCameraRequestId && currentId_ == kInvalidCameraRequestId && blendT_ >= 1.0f) {
			lastOutput_ = pose;
			hasLastOutput_ = true;
			shakeWeight_ = 1.0f;
			return;
		}

		if (topId != currentId_) {
			BeginSwitch(topIndex, topId, pose, ctx);
		}

		// 目標姿勢(コントローラがあればその出力、無ければ通常カメラ)
		CameraPose target = pose;
		float targetShake = 1.0f;
		CameraRequestId finishedId = kInvalidCameraRequestId;

		const int activeIndex = FindTopIndex(); // OnEnter内でPush/Releaseされた場合に備えて取り直す
		if (activeIndex >= 0) {
			// Evaluate中にPush/Releaseされても安全なよう、必要なものを先にコピーする
			const CameraRequestId activeId = entries_[activeIndex].id;
			const std::shared_ptr<ICameraController> controller = entries_[activeIndex].request.controller;
			targetShake = entries_[activeIndex].request.allowShake ? 1.0f : 0.0f;

			if (!controller->Evaluate(ctx, target)) finishedId = activeId;
		}

		// ブレンド
		if (blendT_ < 1.0f) {
			blendT_ = std::min(1.0f, blendT_ + ctx.dt / std::max(blendDuration_, 1e-4f));
		}
		if (blendT_ >= 1.0f) {
			pose = target;
			shakeWeight_ = targetShake;
		}
		else {
			const float s = CameraMath::Ease(blendEase_, blendT_);
			pose = CameraPose::Lerp(blendFrom_, target, s);
			shakeWeight_ = CameraMath::Lerp(blendFromShake_, targetShake, s);
		}

		lastOutput_ = pose;
		hasLastOutput_ = true;

		if (finishedId != kInvalidCameraRequestId) Release(finishedId);
	}

private:
	struct Entry {
		CameraRequestId id = kInvalidCameraRequestId;
		CameraRequest request;
		bool entered = false;
	};
	struct Retired {
		CameraRequestId id = kInvalidCameraRequestId;
		CameraRequest request;
		bool entered = false;
	};

	// 最高優先度(同優先度なら後勝ち)のエントリのindex。無ければ-1。
	int FindTopIndex() const {
		int best = -1;
		for (int i = 0; i < static_cast<int>(entries_.size()); ++i) {
			if (best < 0 || entries_[i].request.priority >= entries_[best].request.priority) best = i;
		}
		return best;
	}

	void ReleaseExpired() {
		std::vector<CameraRequestId> expired;
		for (const Entry& entry : entries_) {
			if (entry.request.hasLifetimeOwner && entry.request.lifetimeOwner.Resolve() == nullptr) {
				expired.push_back(entry.id);
			}
		}
		for (CameraRequestId id : expired) Release(id);
	}

	// 解放済みリクエストのOnExitを呼び、「今のcurrentが外れた」情報を記録する。
	void FlushRetired(const CameraContext& ctx) {
		if (retired_.empty()) return;

		std::vector<Retired> retired;
		retired.swap(retired_); // OnExit内でReleaseされても安全なよう、先に取り出す

		for (Retired& r : retired) {
			if (r.id == currentId_) {
				currentRemoved_ = true;
				leavingOut_ = r.request.blendOut;
				adoptPending_ = r.request.inheritAimOnExit;
			}
			if (r.entered && r.request.controller) r.request.controller->OnExit(ctx);
		}
	}

	// 有効なリクエストが切り替わる瞬間の処理(スナップショットとブレンド設定)。
	void BeginSwitch(int topIndex, CameraRequestId topId, const CameraPose& rigPose, const CameraContext& ctx) {
		blendFrom_ = hasLastOutput_ ? lastOutput_ : rigPose;
		blendFromShake_ = shakeWeight_;

		CameraBlendSpec spec;
		if (currentRemoved_) {
			spec = leavingOut_;            // 外れた側のblendOutで戻る
		}
		else if (topIndex >= 0) {
			spec = entries_[topIndex].request.blendIn; // 割り込んだ側のblendInで入る
		}

		if (adoptPending_) {
			adoptPose_ = blendFrom_;
			adoptValid_ = true;
		}
		adoptPending_ = false;
		currentRemoved_ = false;

		blendEase_ = spec.ease;
		blendDuration_ = spec.duration;
		blendT_ = (spec.duration > 0.0f) ? 0.0f : 1.0f;
		currentId_ = topId;

		if (topIndex >= 0 && !entries_[topIndex].entered) {
			entries_[topIndex].entered = true;
			const std::shared_ptr<ICameraController> controller = entries_[topIndex].request.controller;
			controller->OnEnter(ctx); // この中でPush/Releaseされても、以降はindexを使わない
		}
	}

	std::vector<Entry> entries_;
	std::vector<Retired> retired_;
	CameraRequestId nextId_ = 1;
	CameraRequestId currentId_ = kInvalidCameraRequestId; // 直近のResolveで有効だったリクエスト

	// ブレンド状態
	CameraPose blendFrom_;
	float blendFromShake_ = 1.0f;
	float blendT_ = 1.0f; // 1=ブレンド完了
	float blendDuration_ = 0.0f;
	CameraEase blendEase_ = CameraEase::SmoothStep;

	CameraPose lastOutput_;
	bool hasLastOutput_ = false;
	float shakeWeight_ = 1.0f;

	// currentが解放されたことの記録(次の切り替えでblendOutを使うため)
	bool currentRemoved_ = false;
	CameraBlendSpec leavingOut_;

	// inheritAimOnExit
	bool adoptPending_ = false;
	bool adoptValid_ = false;
	CameraPose adoptPose_;
};
