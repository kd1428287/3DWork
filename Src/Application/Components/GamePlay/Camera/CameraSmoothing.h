#pragma once
#include <algorithm>
#include <cmath>

// ============================================================
// カメラ用の平滑化/イージング関数。
// 依存はstdのみ(Math型に依存しない)ので単体でテストできる。
// ============================================================

enum class CameraEase {
	Linear,
	SmoothStep,
	EaseOutCubic,
	EaseInOutCubic,
};

namespace CameraMath {

	constexpr float kPi = 3.14159265358979323846f;
	constexpr float kTwoPi = kPi * 2.0f;
	constexpr float kDegToRad = kPi / 180.0f;
	constexpr float kRadToDeg = 180.0f / kPi;

	constexpr float DegToRad(float degrees) { return degrees * kDegToRad; }
	constexpr float RadToDeg(float radians) { return radians * kRadToDeg; }

	inline float Lerp(float a, float b, float t) { return a + (b - a) * t; }

	// fromからtoへの最短回転量(ラジアン, -PI..PI)
	inline float DeltaAngle(float from, float to) {
		return std::atan2(std::sin(to - from), std::cos(to - from));
	}

	// 臨界減衰のばね(Unity SmoothDamp相当)。
	// smoothTimeは「目標に追いつくおおよその秒数」。velocityは呼び出し側が保持する。
	// dt<=0(停止中)では何もしない。
	inline float SmoothDamp(float current, float target, float& velocity, float smoothTime, float dt) {
		if (dt <= 0.0f) return current;

		smoothTime = std::max(0.0001f, smoothTime);
		const float omega = 2.0f / smoothTime;
		const float x = omega * dt;
		const float expo = 1.0f / (1.0f + x + 0.48f * x * x + 0.235f * x * x * x);

		const float change = current - target;
		const float temp = (velocity + omega * change) * dt;
		velocity = (velocity - omega * temp) * expo;
		float output = target + (change + temp) * expo;

		// 目標を行き過ぎないようにする
		if ((target - current > 0.0f) == (output > target)) {
			output = target;
			velocity = 0.0f;
		}
		return output;
	}

	inline float SmoothDampAngle(float current, float target, float& velocity, float smoothTime, float dt) {
		return SmoothDamp(current, current + DeltaAngle(current, target), velocity, smoothTime, dt);
	}

	inline float Ease(CameraEase ease, float t) {
		t = std::clamp(t, 0.0f, 1.0f);
		switch (ease) {
		case CameraEase::SmoothStep:
			return t * t * (3.0f - 2.0f * t);
		case CameraEase::EaseOutCubic: {
			const float u = 1.0f - t;
			return 1.0f - u * u * u;
		}
		case CameraEase::EaseInOutCubic:
			return (t < 0.5f) ? 4.0f * t * t * t : 1.0f - std::pow(-2.0f * t + 2.0f, 3.0f) * 0.5f;
		case CameraEase::Linear:
		default:
			return t;
		}
	}

} // namespace CameraMath
