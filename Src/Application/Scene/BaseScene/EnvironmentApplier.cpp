#include "EnvironmentApplier.h"
#include "Application/main.h"
#include "Application/Definitions/Scene/EnvironmentData.h"

void EnvironmentApplier::Apply(const EnvironmentData& env)
{
	auto& post = KdShaderManager::Instance().m_postProcessShader;
	auto& ambient = KdShaderManager::Instance().WorkAmbientController();

	// ライト・フォグ
	const DirLightData& light = env.dirLight;
	ambient.SetDirLight(light.direction, light.color);
	ambient.SetDirLightShadowArea(Math::Vector2(light.shadowArea[0], light.shadowArea[1]), light.shadowHeight);
	ambient.SetFogEnable(env.fog.distanceEnable, env.fog.heightEnable);
	ambient.SetheightFog(env.fog.height.color, env.fog.height.top, env.fog.height.bottom, env.fog.height.distance);
	ambient.SetAmbientLight(Math::Vector4(env.ambient[0], env.ambient[1], env.ambient[2], env.ambient[3]));

	// ポストプロセス
	const PostProcessData& p = env.post;
	post.SetFarClippingDistance(p.farClip);
	post.SetFocusRange(p.focusNear, p.focusFar);
	post.SetExposure(p.exposure);
	post.SetContrast(p.contrast);
	post.SetSaturation(p.saturation);
	post.SetTemperature(p.temperature);
	post.SetTint(p.tint);

	post.SetMotionBlurEnabled(p.motionBlur.enabled);
	post.SetMotionBlurStrength(p.motionBlur.strength);
	post.SetMotionBlurMaxLength(p.motionBlur.maxLength);
	post.SetMotionBlurObjectStrength(p.motionBlur.objectStrength);

	// 質感テクスチャは指定があるときだけ差し替える(無指定でもintensity=0で見えなくなる)
	const SurfaceData& s = p.surface;
	if (!s.texture.empty()) { post.SetSurfaceTexture(KdAssets::Instance().m_textures.GetData(s.texture)); }
	post.SetSurfaceIntensity(s.intensity);
	post.SetSurfaceLumaRange(s.lumaRange[0], s.lumaRange[1]);
	post.SetSurfaceTransform({ s.tiling[0], s.tiling[1] }, { s.offset[0], s.offset[1] });
	post.SetSurfaceJitter(s.jitter);
}
