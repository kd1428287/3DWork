#include "Application/main.h"
#include "ShapeEffectDispatcher.h"
#include "Application/Definitions/Loaders/ShapeEffectDataLoader.h"
#include "Framework/Shader/KdShaderManager.h"

std::vector<ShapeEffectDispatcher*> ShapeEffectDispatcher::s_instances;
std::mutex ShapeEffectDispatcher::s_instancesMutex;

namespace
{
	size_t QueueIndex(ParticleDrawPass pass) { return (pass == ParticleDrawPass::Bright) ? 1 : 0; }
}

bool ShapeEffectDispatcher::Init(const std::string& dataPath)
{
	dataPath_ = dataPath;
	LoadData(dataPath_);

	std::lock_guard<std::mutex> lock(s_instancesMutex);
	s_instances.push_back(this);

	return true;
}

void ShapeEffectDispatcher::Release()
{
	{
		std::lock_guard<std::mutex> lock(s_instancesMutex);
		s_instances.erase(std::remove(s_instances.begin(), s_instances.end(), this), s_instances.end());
	}

	for (auto& q : queues_) { q.clear(); }
	definitions_.clear();
}

void ShapeEffectDispatcher::RegisterDefinition(const std::string& name, const ShapeEffectDefinition& def)
{
	definitions_[name] = def;
}

bool ShapeEffectDispatcher::LoadData(const std::string& path)
{
	ShapeEffectDataFile data;
	if (!ShapeEffectDataLoader::Load(path, data)) { return false; }

	for (const ShapeEffectData& effect : data.Effects)
	{
		ShapeEffectDefinition def;
		def.Params = effect.Params;
		def.Parts = effect.Parts;

		// 動きは定義ごとに1つ作って全インスタンスで共有する(Buildのたびにキー列をコピーしない)
		for (ShapePart& part : def.Parts)
		{
			auto motion = std::make_shared<KeyframeMotion>();
			motion->keys = std::move(part.Keys);
			part.Keys.clear();
			part.Motion = std::move(motion);
		}
		definitions_[effect.Name] = std::move(def);
	}
	return true;
}

void ShapeEffectDispatcher::NotifyDataSaved(const std::string& path)
{
	std::lock_guard<std::mutex> lock(s_instancesMutex);

	for (ShapeEffectDispatcher* dispatcher : s_instances)
	{
		if (dispatcher->dataPath_ == path) { dispatcher->reloadRequested_.store(true, std::memory_order_release); }
	}
}

bool ShapeEffectDispatcher::Build(const std::string& name, ShapeEffectInstance& out)
{
	// 再生中のインスタンスは旧定義のまま最後まで再生し、以降のBuildから新定義になる
	if (reloadRequested_.exchange(false, std::memory_order_acq_rel)) { LoadData(dataPath_); }

	auto it = definitions_.find(name);
	if (it == definitions_.end()) { return false; }

	out.Init(it->second.Params, it->second.Parts, &textureProvider_);
	return true;
}

void ShapeEffectDispatcher::Submit(ParticleDrawPass pass, const ShapeEffectInstance& instance, const Math::Matrix& base, float scale)
{
	const Math::Vector3 camPos = KdShaderManager::Instance().GetCameraCB().CamPos;
	const float distSq = Math::Vector3::DistanceSquared(base.Translation(), camPos);

	queues_[QueueIndex(pass)].push_back({ &instance, base, scale, distSq });
}

void ShapeEffectDispatcher::Flush(ParticleDrawPass pass)
{
	std::vector<Submitted>& queue = queues_[QueueIndex(pass)];
	if (queue.empty()) { return; }

	// 半透明の重なりが破綻しないよう、遠い物から描く
	std::stable_sort(queue.begin(), queue.end(),
		[](const Submitted& a, const Submitted& b) { return a.distSq > b.distSq; });

	// Defaultパスはエフェクト層へ描く(EffectDispatcherと同じ)
	KdPostProcessShader& postProcess = KdShaderManager::Instance().m_postProcessShader;
	const bool useEffectLayer = (pass == ParticleDrawPass::Default);
	if (useEffectLayer) { postProcess.BeginEffectLayer(); }

	for (const Submitted& s : queue) { s.instance->Draw(s.base, s.scale); }

	if (useEffectLayer) { postProcess.EndEffectLayer(); }

	queue.clear();
}
