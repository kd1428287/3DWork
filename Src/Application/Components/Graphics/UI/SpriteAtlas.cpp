#include "Framework/KdFramework.h"

#include <iostream>

#include "SpriteAtlas.h"
#include "Text/TextComponent.h"
#include "Application/Definitions/UI/SpriteAtlasData.h"

void SpriteAtlas::AddFrame(const std::string& name, const std::string& texturePath, const Math::Rectangle& src)
{
	if (!KdFileExistence(texturePath))
	{
		std::cerr << "[SpriteAtlas Warning] texture not found: " << texturePath << std::endl;
		return;
	}

	SpriteFrame frame;
	frame.texture = KdAssets::Instance().m_textures.GetData(texturePath);
	frame.src = src;
	m_frames[name] = frame;
}

bool SpriteAtlas::GetFrame(const std::string& name, SpriteFrame& out) const
{
	auto it = m_frames.find(name);
	if (it == m_frames.end()) return false;

	out = it->second;
	return true;
}

bool SpriteAtlas::Load(const std::string& jsonPath)
{
	SpriteAtlasFile file;
	if (!LoadSpriteAtlasFile(jsonPath, file))
	{
		std::cerr << "[SpriteAtlas Error] Failed to load: " << jsonPath << std::endl;
		return false;
	}

	if (file.texture.empty())
	{
		std::cerr << "[SpriteAtlas Error] \"texture\" is missing: " << jsonPath << std::endl;
		return false;
	}

	for (auto& f : file.frames)
	{
		AddFrame(f.name, file.texture, Math::Rectangle(f.x, f.y, f.w, f.h));
	}

	// keysは並び順がそのまま優先順位になる
	for (auto& list : file.keys)
	{
		for (auto& k : list.keys)
		{
			SpriteFrame frame;
			if (!GetFrame(k.frame, frame))
			{
				std::cerr << "[SpriteAtlas Warning] frame not found: " << k.frame << std::endl;
				continue;
			}
			TextComponent::RegisterKeyIcon(k.code, frame, list.device);
		}
	}

	for (auto& a : file.actions)
	{
		SpriteFrame frame;
		if (!GetFrame(a.frame, frame))
		{
			std::cerr << "[SpriteAtlas Warning] frame not found: " << a.frame << std::endl;
			continue;
		}
		TextComponent::RegisterIcon(a.action, frame, a.device);
	}

	std::cout << "[SpriteAtlas] loaded: " << jsonPath << " (frames: " << file.frames.size() << ")" << std::endl;
	return true;
}
