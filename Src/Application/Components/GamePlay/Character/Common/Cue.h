#pragma once


struct When
{
	enum class Segment {} seg;	// セグメント指定
	float time = 0.0f;			// 基準点からの経過秒
	bool fromEnd = false;		// 基準点を最後にするかどうか
};

struct AnchorSpec {
	enum class Space { Owner, Weapon, Bone } space;
	std::string name;        // Weapon=スロット名 / Bone=ボーン名
	Math::Vector3 offset;
	enum class OffsetSpace { Owner, Anchor } offsetSpace;  // オフセットを回す基準
};

struct CueSpec {                 // 不変・共有(今のIFeedbackActionと同じ扱い)
	When      from, to;          // to無し=瞬間
	AnchorSpec anchor; 
	DirSpec dir;
	std::string kind;  
	nlohmann::json params;
	Interrupt onInterrupt;       // Cancel / End / Keep(飛ばした物は残す等)
	std::string tag;             // 条件付き無効化用(後述)
};

class ICueAction {               // 種類ごと。Registry登録
	virtual CueRunPtr Begin(CueContext&, const Placement&) const = 0; // 瞬間はnullptr
};

class ICueRun { virtual void Update(float) {}; virtual void End() {}; virtual void Cancel() {}; };