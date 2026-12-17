#pragma once
#include <vector>
#include "CameraTypes.h"
#include "CameraDirector.h"

// ============================================================
// イベントカメラの「ショット」を表すデータ(キーフレーム列)。ロジックは持たない。
// 評価はShotCameraControllerが行う。
//
// 考え方:
//   カメラ姿勢 = 「位置」と「注視点」の2本の軌道 + FOV。
//   それぞれをキーフレームで指定し、区間ごとにイージングして補間する。
//   回転は、補間した位置から補間した注視点を向く形で毎フレーム求める(ロールは0)。
//
// 各点(位置・注視点)は、何を基準に置くかをShotRefで選ぶ。
//   「通常カメラ(Rig)」を基準にできるので、
//   「任意の位置から始まり、通常カメラの位置へ収まる」ショットを書ける。
//   アンカー(基準となる対象)は、ShotCameraController側で渡す(プレイヤー、ボス、固定点など)。
// ============================================================

enum class ShotRef {
	World,      // ワールド座標そのもの
	Anchor,     // アンカー + ワールド軸のオフセット
	AnchorRig,  // アンカー + 通常カメラの向き基準のオフセット。
	            //   x=通常カメラの右、y=上、z=通常カメラ側(背後)へ。z<0はアンカーを挟んだ反対側(正面)
	Rig,        // 通常カメラ。位置なら通常カメラの位置、注視点なら通常カメラが今見ている点(valueは無視)
};

struct ShotPoint {
	ShotRef ref = ShotRef::Rig;
	Math::Vector3 value = Math::Vector3::Zero;

	static ShotPoint World(const Math::Vector3& v) { return { ShotRef::World, v }; }
	static ShotPoint Anchor(const Math::Vector3& v) { return { ShotRef::Anchor, v }; }
	static ShotPoint AnchorRig(const Math::Vector3& v) { return { ShotRef::AnchorRig, v }; }
	static ShotPoint Rig() { return { ShotRef::Rig, Math::Vector3::Zero }; }
};

struct CameraKey {
	float time = 0.0f;                   // ショット開始からの秒数(キーはtime昇順に並べる)
	ShotPoint position = ShotPoint::Rig();
	ShotPoint look = ShotPoint::Rig();   // 注視点
	float fov = 0.0f;                    // 度。0以下なら通常カメラのFOV

	// 以下は「前のキーからこのキーへ向かう区間」の設定(最初のキーでは無視)
	CameraEase ease = CameraEase::SmoothStep;

	// 0以外にすると、この区間の位置をアンカーの周りの円運動にする。
	// 約n周(符号で回る向き)。終点に正確に着くよう、端数は自動で合わせる。
	// 0なら、2点間を直線で補間する。
	float orbitTurns = 0.0f;
};

struct CameraShot {
	std::vector<CameraKey> keys;  // 2つ以上

	// trueなら最後のキーで止まって、外からReleaseされるまで続ける。falseなら最後のキーで終了する。
	bool holdLastKey = false;

	// CameraRequestへそのまま渡す設定
	int priority = 10;
	CameraBlendSpec blendIn = { 0.4f, CameraEase::SmoothStep };  // 通常カメラ→ショット
	CameraBlendSpec blendOut = { 0.4f, CameraEase::SmoothStep }; // ショット→通常カメラ
	bool allowShake = true;
	bool blockCameraInput = true;
	bool inheritAimOnExit = false;
};

// よく使うショットの組み立て例(ただのデータ生成。ここに無い動きは、CameraShotを直接組めばよい)
namespace CameraShots
{
	// 通常カメラの反対側(=背後が通常位置なら正面)から、アンカーの周りをturns周して通常カメラへ収まる。
	// turnsはn.5周が目安(反対側から始まり、ちょうど背後へ着く)。負で逆回り。
	// 始点と終点が通常カメラと一致するので、ブレンドは0にしている。
	inline CameraShot OrbitIntro(float duration = 2.5f, float turns = 1.5f,
		float startRadius = 2.5f, float startHeight = -0.3f, float lookHeight = -0.4f)
	{
		CameraKey start;
		start.time = 0.0f;
		start.position = ShotPoint::AnchorRig({ 0.0f, startHeight, -startRadius });
		start.look = ShotPoint::Anchor({ 0.0f, lookHeight, 0.0f });

		CameraKey end;
		end.time = duration;
		end.ease = CameraEase::EaseInOutCubic;
		end.orbitTurns = turns; // position/lookは既定のRig(通常カメラ)

		CameraShot shot;
		shot.keys = { start, end };
		shot.blendIn.duration = 0.0f;
		shot.blendOut.duration = 0.0f;
		shot.allowShake = false;
		return shot;
	}
}
