
#pragma once

// ============================================================
// TweenMoveComponent(演出移動)
//
// 開始位置→終了位置へ、指定時間で遷移させるコンポーネント。
//
// 開始位置→終了位置へ指定時間で移動する。
// 動作中は内力・外力より優先される(調停はMotionComposerComponent)。
// Transformは直接書かず、Advance()で現在位置を更新するだけ。
//
// 生成時にアタッチしたままにするので、動作中かは IsActive() で判定すること。
// 開始はPlay()、中断はCancel()。
// ============================================================
class TweenMoveComponent : public ComponentBase {
public:
	explicit TweenMoveComponent(GameObject* owner) : ComponentBase(owner) {
		SetEnabled(false);
	}

	void Awake() override {
		transform_ = GetOwner()->GetComponent<TransformComponent>();
	}

	// 新しいTweenを開始する。呼び出した瞬間にTransformをfromへスナップし、
	// enabled_をtrueにする。onCompleteを積みたい場合はPlay()の後に
	// SetOnComplete()を呼ぶこと(Play()側でonComplete_はクリアされる)。
	void Play(const Math::Vector3& from, const Math::Vector3& to, float duration) {
		from_ = from;
		to_ = to;
		duration_ = duration;
		elapsed_ = 0.0f;
		currentPosition_ = from_;
		onComplete_ = nullptr;
		SetEnabled(true);

		if (transform_) transform_->SetPosition(from_);
	}

	void Advance(float deltaTime) {
		if (!IsEnabled()) return;

		elapsed_ += deltaTime;
		const float t = (duration_ > 0.0f) ? std::min(elapsed_ / duration_, 1.0f) : 1.0f;
		const float eased = EaseOutCubic(t);

		currentPosition_ = Math::Vector3::Lerp(from_, to_, eased);

		if (t >= 1.0f) {
			SetEnabled(false);
			auto onComplete = std::move(onComplete_);
			onComplete_ = nullptr;
			if (onComplete) onComplete();
		}
	}

	void SetOnComplete(std::function<void()> callback) {
		onComplete_ = std::move(callback);
	}

	// 中断する。onComplete_は呼ばない。
	void Cancel() { SetEnabled(false); }

	// 動作中(=内力・外力に優越して位置を決めてよい状態)かどうか。
	// コンポーネントの存在自体は常にtrueなので、稼働判定は必ずこちらを使う。
	bool IsActive() const { return IsEnabled(); }

	// Advance()で算出された、このフレームの絶対位置。
	const Math::Vector3& GetCurrentPosition() const { return currentPosition_; }

private:
	static float EaseOutCubic(float t) { return 1.0f - std::pow(1.0f - t, 3.0f); }

	Math::Vector3 from_ = Math::Vector3::Zero;
	Math::Vector3 to_ = Math::Vector3::Zero;
	float duration_ = 0.0f;
	float elapsed_ = 0.0f;
	Math::Vector3 currentPosition_ = Math::Vector3::Zero;
	TransformComponent* transform_ = nullptr;
	std::function<void()> onComplete_;
};
