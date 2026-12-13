#include "Framework/KdFramework.h"

#include "TextComponent.h"
#include "Application/Components/Graphics/UI/UITransformComponent.h"

// ボタン名 -> (デバイス名 -> 画像)。デバイス名が空なら共通
static std::unordered_map<std::string, std::unordered_map<std::string, SpriteFrame>>& IconTable()
{
	static std::unordered_map<std::string, std::unordered_map<std::string, SpriteFrame>> table;
	return table;
}

// デバイス名 -> 入力コードと画像の並び。並び順がそのまま表示の優先順位
static std::unordered_map<std::string, std::vector<std::pair<int, SpriteFrame>>>& KeyIconTable()
{
	static std::unordered_map<std::string, std::vector<std::pair<int, SpriteFrame>>> table;
	return table;
}

// 入力コード群のうち、登録済みで最も優先順位が高いキーの画像
static const SpriteFrame* PickKeyFrame(const std::string& device, const std::vector<int>& codes)
{
	auto keys = KeyIconTable().find(device);
	if (keys == KeyIconTable().end()) return nullptr;

	for (auto& key : keys->second)
	{
		if (std::find(codes.begin(), codes.end(), key.first) != codes.end()) return &key.second;
	}
	return nullptr;
}

// 1. 名前の直接指定 2. ボタンの割り当てキー 3. 軸の上左下右キー 4. 共通の直接指定、の順で探す
static bool FindIcons(const std::string& name, std::vector<SpriteFrame>& out)
{
	auto& input = KdInputManager::Instance();
	const std::string& device = input.GetLastActiveDevice();

	auto named = IconTable().find(name);

	if (named != IconTable().end())
	{
		auto dev = named->second.find(device);
		if (dev != named->second.end())
		{
			out.push_back(dev->second);
			return true;
		}
	}

	std::vector<int> codes;
	if (input.GetButtonCodes(name, codes))
	{
		if (const SpriteFrame* frame = PickKeyFrame(device, codes))
		{
			out.push_back(*frame);
			return true;
		}
	}

	// 軸は上・左・下・右の順に並べる(WASDなど)。1方向でも画像が無ければ使わない
	std::vector<std::vector<int>> dirs;
	if (input.GetAxisDirectionCodes(name, dirs) && dirs.size() == 4)
	{
		static const int order[4] = { 0, 3, 2, 1 };	// 入力側は上・右・下・左
		std::vector<SpriteFrame> frames;
		for (int idx : order)
		{
			const SpriteFrame* frame = PickKeyFrame(device, dirs[idx]);
			if (!frame) break;
			frames.push_back(*frame);
		}
		if (frames.size() == 4)
		{
			out = std::move(frames);
			return true;
		}
	}

	if (named != IconTable().end())
	{
		auto common = named->second.find("");
		if (common != named->second.end())
		{
			out.push_back(common->second);
			return true;
		}
	}
	return false;
}

// 画像1枚をそのまま使うフレームを作る
static bool MakeFrameFromPath(const std::string& path, SpriteFrame& out)
{
	if (!KdFileExistence(path))
	{
		OutputDebugStringA(("TextComponent: icon texture not found: " + path + "\n").c_str());
		return false;
	}

	out = SpriteFrame();
	out.texture = KdAssets::Instance().m_textures.GetData(path);
	return out.IsValid();
}

void TextComponent::RegisterKeyIcon(int code, const SpriteFrame& frame, const std::string& device)
{
	if (!frame.IsValid()) return;

	auto& list = KeyIconTable()[device];
	for (auto& key : list)
	{
		if (key.first == code) { key.second = frame; return; }
	}
	list.emplace_back(code, frame);
}

void TextComponent::RegisterKeyIcon(int code, const std::string& path, const std::string& device)
{
	SpriteFrame frame;
	if (MakeFrameFromPath(path, frame)) RegisterKeyIcon(code, frame, device);
}

void TextComponent::RegisterIcon(const std::string& name, const SpriteFrame& frame, const std::string& device)
{
	if (!frame.IsValid()) return;
	IconTable()[name][device] = frame;
}

void TextComponent::RegisterIcon(const std::string& name, const std::string& path, const std::string& device)
{
	SpriteFrame frame;
	if (MakeFrameFromPath(path, frame)) RegisterIcon(name, frame, device);
}

void TextComponent::ClearIcons()
{
	IconTable().clear();
	KeyIconTable().clear();
}

void TextComponent::Awake()
{
	ui_ = GetOwner()->GetComponent<UITransformComponent>();
}

void TextComponent::SetText(const std::string& text)
{
	if (m_text == text) return;
	m_text = text;
	m_dirty = true;
}

void TextComponent::SetFontNo(int fontNo)
{
	// KdFontManagerの登録数(0～9)に収める
	fontNo = std::clamp(fontNo, 0, 9);
	if (m_fontNo == fontNo) return;
	m_fontNo = fontNo;
	m_dirty = true;
}

void TextComponent::SetAntiAliasing(int level)
{
	level = std::clamp(level, 0, 3);
	if (m_antiAliasing == level) return;
	m_antiAliasing = level;
	m_dirty = true;
}

void TextComponent::ParseLine(const std::string& line, Line& out)
{
	std::string run;

	// 溜めた文字列を1要素にする
	auto flush = [&]()
	{
		if (run.empty()) return;
		Segment seg;
		seg.text = KdFontManager::Instance().CreateFontTexture(m_fontNo, run, m_antiAliasing);
		out.segments.push_back(seg);
		run.clear();
	};

	// '(' '*' ')'はShift-JISの2バイト目に現れないので、1バイトずつ見て安全
	size_t i = 0;
	while (i < line.size())
	{
		if (line.compare(i, 2, "(*") == 0)
		{
			const size_t close = line.find("*)", i + 2);
			if (close != std::string::npos)
			{
				const std::string name = line.substr(i + 2, close - (i + 2));

				m_hasIconToken = true;

				std::vector<SpriteFrame> frames;
				if (FindIcons(name, frames))
				{
					flush();
					for (auto& frame : frames)
					{
						Segment seg;
						seg.icon = frame;
						out.segments.push_back(seg);
					}
					i = close + 2;
					continue;
				}
				// 未登録は文字列のまま表示する(気づけるように)
				OutputDebugStringA(("TextComponent: icon not found: " + name + "\n").c_str());
			}
		}
		run += line[i++];
	}
	flush();
}

void TextComponent::Rebuild()
{
	m_dirty = false;
	m_lines.clear();
	m_lineHeight = 0;
	m_hasIconToken = false;
	m_builtDeviceVersion = KdInputManager::Instance().GetLastActiveDeviceVersion();

	// '\n'で行に分割(Shift-JISの2バイト目に0x0Aは現れないので安全)
	size_t start = 0;
	while (true)
	{
		size_t end = m_text.find('\n', start);
		std::string line = m_text.substr(start, end == std::string::npos ? std::string::npos : end - start);

		if (!line.empty() && line.back() == '\r') line.pop_back();

		Line l;
		ParseLine(line, l);

		// 行の高さは全文字テクスチャの最大値
		for (auto& seg : l.segments)
		{
			if (!seg.text) continue;
			for (auto& ch : seg.text->GetTexList())
			{
				if (ch->FontTex) m_lineHeight = std::max(m_lineHeight, (float)ch->FontTex->GetInfo().Height);
			}
		}
		m_lines.push_back(std::move(l));

		if (end == std::string::npos) break;
		start = end + 1;
	}

	// アイコンのみの文字列は、アイコン自身の高さを行の高さにする
	if (m_lineHeight <= 0.0f)
	{
		for (auto& l : m_lines)
		{
			for (auto& seg : l.segments)
			{
				if (seg.icon.IsValid()) m_lineHeight = std::max(m_lineHeight, (float)seg.icon.Height());
			}
		}
	}

	// 行の高さが決まってから、アイコンの大きさと行の幅を確定する
	for (auto& l : m_lines)
	{
		l.width = 0;
		for (auto& seg : l.segments)
		{
			if (seg.text)
			{
				seg.width = (float)seg.text->GetTotalWidth();
			}
			else if (seg.icon.IsValid() && seg.icon.Height() > 0)
			{
				// 縦横比を保って、高さを行の高さに合わせる(切り出し範囲の比率)
				seg.height = m_lineHeight * m_iconScale;
				seg.width = seg.height * seg.icon.Width() / seg.icon.Height();
			}
			l.width += seg.width;
		}
	}
}

void TextComponent::DrawSprite()
{
	// UITransformがAwake後に追加された場合に備えて、ここでも探す
	if (!ui_) ui_ = GetOwner()->GetComponent<UITransformComponent>();
	if (!ui_)
	{
		if (!m_warned)
		{
			m_warned = true;
			OutputDebugStringA("TextComponent: UITransformComponent is required\n");
		}
		return;
	}

	// 透明なら描画しない。alphaは本体色と縁の色の両方に掛ける
	const float alpha = ui_->GetAlpha();
	if (alpha <= 0.0f) return;
	Math::Color color = m_color;
	Math::Color outlineColor = m_outlineColor;
	color.w *= alpha;
	outlineColor.w *= alpha;
	// アイコンは色を付けず、alphaだけ反映する
	const Math::Color iconColor(1.0f, 1.0f, 1.0f, alpha);

	// 入力デバイスが切り替わったら、アイコンを選び直す
	if (m_hasIconToken && m_builtDeviceVersion != KdInputManager::Instance().GetLastActiveDeviceVersion()) m_dirty = true;

	if (m_dirty) Rebuild();
	if (m_lines.empty()) return;

	Math::Vector2 base;
	if (!ui_->Resolve(base)) return;

	const Math::Vector2 scale = ui_->GetScale();
	const Math::Vector2 pivot = ui_->GetPivot();

	// 文字ブロックの大きさ(拡大率適用後)
	const float lineH = m_lineHeight * scale.y;
	float blockW = 0.0f;
	for (auto& line : m_lines) blockW = std::max(blockW, line.width * scale.x);
	const float blockH = lineH * (float)m_lines.size();

	// pivotがブロックのどこかを基準点に合わせる。Y上向きなので上端はbase.y + blockH*(1-pivot.y)
	const float left = base.x - blockW * pivot.x;
	float y = base.y + blockH * (1.0f - pivot.y) - lineH;

	auto& shader = KdShaderManager::Instance().m_spriteShader;

	// pass0=アウトライン / pass1=本体とアイコン。縁を全部描いてから本体を重ねる
	for (int pass = 0; pass < 2; ++pass)
	{
		if (pass == 0 && m_outlineWidth <= 0) continue;

		float py = y;
		for (auto& line : m_lines)
		{
			const float lineW = line.width * scale.x;

			float x = left;
			if (m_align == Align::Center)		x += (blockW - lineW) * 0.5f;
			else if (m_align == Align::Right)	x += blockW - lineW;

			for (auto& seg : line.segments)
			{
				// アイコン(縁は付けないが、文字送りはpass0でも進める)
				if (seg.icon.IsValid())
				{
					const float w = seg.width * scale.x;
					const float h = seg.height * scale.y;
					if (pass == 1)
					{
						// 行の中で縦中央に合わせる
						const float iy = py + (lineH - h) * 0.5f;
						shader.DrawTex(seg.icon.texture.get(), (int)x, (int)iy, (int)(w + 0.5f), (int)(h + 0.5f), seg.icon.SrcRect(), &iconColor, Math::Vector2(0.0f, 0.0f));
					}
					x += w;
					continue;
				}

				if (!seg.text) continue;

				for (auto& ch : seg.text->GetTexList())
				{
					if (!ch->FontTex) continue;

					const float w = ch->FontTex->GetInfo().Width * scale.x;
					const float h = ch->FontTex->GetInfo().Height * scale.y;

					if (pass == 0)
					{
						// 縁は両側にoutline分はみ出す。文字送りは変えない
						if (auto o = ch->GetOutlineTex(m_outlineWidth))
						{
							const float ox = m_outlineWidth * scale.x;
							const float oy = m_outlineWidth * scale.y;
							shader.DrawTex(o.get(), (int)(x - ox), (int)(py - oy), (int)(w + ox * 2.0f + 0.5f), (int)(h + oy * 2.0f + 0.5f), nullptr, &outlineColor, Math::Vector2(0.0f, 0.0f));
						}
					}
					else
					{
						// pivot(0,0)で左下基準になる
						shader.DrawTex(ch->FontTex.get(), (int)x, (int)py, (int)(w + 0.5f), (int)(h + 0.5f), nullptr, &color, Math::Vector2(0.0f, 0.0f));
					}
					x += w;
				}
			}
			py -= lineH;
		}
	}
}
