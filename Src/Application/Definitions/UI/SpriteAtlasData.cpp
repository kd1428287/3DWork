#include "Application/main.h"
#include "SpriteAtlasData.h"
#include "Application/Definitions/Loaders/JsonLoader.h"

#include <cctype>
#include <iostream>
#include <unordered_map>

namespace
{
	// 将来スキーマを変える時は、UIData.cppのMigrateToLatestと同じ形でここから変換する
	constexpr int kAtlasFileVersion = 1;

	void Warn(const std::string& msg)
	{
		std::cerr << "[SpriteAtlas Warning] " << msg << std::endl;
	}

	// 全要素が数値の4要素配列ならtrue
	bool IsRect(const nlohmann::json& v)
	{
		if (!v.is_array() || v.size() != 4) return false;
		for (auto& n : v) { if (!n.is_number()) return false; }
		return true;
	}
}

bool ParseKeyCode(const std::string& str, int& out)
{
	std::string name;
	for (char c : str) name += (char)std::toupper((unsigned char)c);
	if (name.compare(0, 3, "VK_") == 0) name.erase(0, 3);
	if (name.empty()) return false;

	if (name.size() == 1 && std::isalnum((unsigned char)name[0]))
	{
		out = name[0];
		return true;
	}

	if (std::isdigit((unsigned char)name[0]))
	{
		out = (int)std::strtol(name.c_str(), nullptr, 0);
		return true;
	}

	// F1～F12
	if (name[0] == 'F' && name.size() <= 3 && std::isdigit((unsigned char)name[1]))
	{
		const int n = std::atoi(name.c_str() + 1);
		if (n >= 1 && n <= 12)
		{
			out = VK_F1 + n - 1;
			return true;
		}
	}

	static const std::unordered_map<std::string, int> table = {
		{ "RETURN", VK_RETURN },	{ "ENTER", VK_RETURN },		{ "ESCAPE", VK_ESCAPE },	{ "ESC", VK_ESCAPE },
		{ "SPACE", VK_SPACE },		{ "TAB", VK_TAB },			{ "BACK", VK_BACK },
		{ "SHIFT", VK_SHIFT },		{ "LSHIFT", VK_LSHIFT },	{ "RSHIFT", VK_RSHIFT },
		{ "CONTROL", VK_CONTROL },	{ "LCONTROL", VK_LCONTROL },{ "RCONTROL", VK_RCONTROL },
		{ "MENU", VK_MENU },
		{ "DELETE", VK_DELETE },	{ "INSERT", VK_INSERT },	{ "HOME", VK_HOME },		{ "END", VK_END },
		{ "PRIOR", VK_PRIOR },		{ "NEXT", VK_NEXT },
		{ "UP", VK_UP },			{ "DOWN", VK_DOWN },		{ "LEFT", VK_LEFT },		{ "RIGHT", VK_RIGHT },
		{ "LBUTTON", VK_LBUTTON },	{ "RBUTTON", VK_RBUTTON },	{ "MBUTTON", VK_MBUTTON },
	};
	auto it = table.find(name);
	if (it == table.end()) return false;

	out = it->second;
	return true;
}

bool LoadSpriteAtlasFile(const std::string& path, SpriteAtlasFile& out)
{
	nlohmann::json root;
	if (!JsonLoader::Load(path, root)) return false;
	if (!root.is_object()) return false;

	// 今はv1のみ。versionは将来のMigrate用に予約している
	(void)kAtlasFileVersion;

	SpriteAtlasFile file;

	if (root.contains("texture") && root["texture"].is_string())
	{
		file.texture = root["texture"].get<std::string>();
	}

	// frames: 名前 -> [x, y, w, h]
	if (root.contains("frames") && root["frames"].is_object())
	{
		for (auto& item : root["frames"].items())
		{
			const auto& v = item.value();
			if (!IsRect(v)) { Warn("frame needs [x, y, w, h]: " + item.key()); continue; }

			SpriteFrameDef f;
			f.name = item.key();
			f.x = v[0].get<int>();
			f.y = v[1].get<int>();
			f.w = v[2].get<int>();
			f.h = v[3].get<int>();
			file.frames.push_back(std::move(f));
		}
	}

	// keys: デバイス名 -> [{ code, frame }]
	if (root.contains("keys") && root["keys"].is_object())
	{
		for (auto& dev : root["keys"].items())
		{
			if (!dev.value().is_array()) continue;

			SpriteKeyList list;
			list.device = dev.key();
			for (auto& e : dev.value())
			{
				SpriteKeyDef k;
				if (!e.is_object() || !e.contains("code") || !e["code"].is_string()
					|| !e.contains("frame") || !e["frame"].is_string()
					|| !ParseKeyCode(e["code"].get<std::string>(), k.code))
				{
					Warn("invalid key entry (" + dev.key() + "): " + path);
					continue;
				}
				k.frame = e["frame"].get<std::string>();
				list.keys.push_back(std::move(k));
			}
			file.keys.push_back(std::move(list));
		}
	}

	// actions: デバイス名 -> { ボタン名: フレーム名 }
	if (root.contains("actions") && root["actions"].is_object())
	{
		for (auto& dev : root["actions"].items())
		{
			if (!dev.value().is_object()) continue;

			for (auto& act : dev.value().items())
			{
				if (!act.value().is_string()) { Warn("invalid action entry: " + act.key()); continue; }

				SpriteActionDef a;
				a.device = dev.key();
				a.action = act.key();
				a.frame = act.value().get<std::string>();
				file.actions.push_back(std::move(a));
			}
		}
	}

	out = std::move(file);
	return true;
}
