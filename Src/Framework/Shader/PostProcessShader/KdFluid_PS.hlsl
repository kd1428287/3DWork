
// Stable Fluids の各工程を1枚のPSで描く(g_passで切り替え)。t0=主入力、t1=副入力
Texture2D		g_tex0 : register(t0);
Texture2D		g_tex1 : register(t1);
SamplerState	g_smp  : register(s0);

cbuffer cbFluid : register(b0)
{
	float2	g_texelSize;	// 1 / シミュレーション解像度
	float	g_dt;
	float	g_dissipation;	// 毎秒の減衰率

	float	g_aspect;		// 幅 / 高さ
	int		g_pass;
	float	g_diffusion;	// 濃度の拡散係数(texel²/秒)
	float	g_vorticity;	// 渦度強調の強さ(1/秒)

	float2	g_splatPos;		// 0〜1の画面座標
	float	g_splatRadius;	// 画面の高さに対する比率
	float	g_ambientScale;	// 水流のノイズの格子数(画面の高さあたり。小さいほどゆったり)

	float3	g_splatValue;	// 速度ならxy、濃度ならx
	float	g_dissipationGain;	// 濃いほど消えやすくする強さ(濃度の移流だけ)

	float2	g_dstSize;		// 占有率の計測グリッドの解像度
	int		g_floorMode;	// 床モードなら1
	float	g_inletCrop;	// 表示から隠す左端の幅(0〜1)

	float	g_streamCenterY;	// 入口の中心の高さ(0〜1)
	float	g_streamHalfWidth;	// 入口の帯の半幅(画面の高さに対する比率)
	float	g_streamSpeed;		// お手本の流れの速さ(texel/秒)
	int		g_clearOutside;		// 移流で領域外から来る値を0にするか

	float	g_streamDensity;	// 入口の濃度
	float	g_gravity;			// 墨が下へ引かれる力(texel/秒²)
	float	g_time;				// 経過時間(秒)
	float	g_ambient;			// ゆるやかな水流の強さ(texel/秒²)
};

struct VSOutput
{
	float4 Pos : SV_Position;
	float2 UV  : TEXCOORD0;
};

// FluidSimulator.hのPassと値を合わせる
#define PASS_ADVECT				0
#define PASS_SPLAT_VELOCITY		1
#define PASS_SPLAT_DENSITY		2
#define PASS_DIVERGENCE			3
#define PASS_JACOBI				4
#define PASS_GRADIENT			5
#define PASS_CURL				6
#define PASS_VORTICITY_FORCE	7
#define PASS_DIFFUSE			8
#define PASS_DISPLAY			9
#define PASS_COVERAGE			10
#define PASS_EMIT_DENSITY		11
#define PASS_BUOYANCY			12
#define PASS_AMBIENT			13
#define PASS_FLOOR_STREAM_VELOCITY	14
#define PASS_FLOOR_STREAM_DENSITY	15

// 墨の見た目の調整値
static const float3 PAPER_COLOR = float3(0.93, 0.91, 0.86);	// 紙の色(生成り)
static const float  PAPER_GRAIN = 0.06;						// 紙のざらつきの強さ
static const float3 INK_COLOR   = float3(0.05, 0.055, 0.065);	// 最も濃い墨の色

float Hash(float2 p)
{
	p = frac(p * float2(123.34, 456.21));
	p += dot(p, p + 45.32);

	return frac(p.x * p.y);
}

float ValueNoise(float2 p)
{
	float2 i = floor(p);
	float2 f = frac(p);
	float2 u = f * f * (3.0 - 2.0 * f);

	return lerp(lerp(Hash(i), Hash(i + float2(1, 0)), u.x),
				lerp(Hash(i + float2(0, 1)), Hash(i + float2(1, 1)), u.x), u.y);
}

// 紙のざらつき(粗いムラから細かい繊維まで重ねる)。0〜1
float PaperNoise(float2 uv)
{
	float2 p = uv * float2(g_aspect, 1.0);

	return 0.5 * ValueNoise(p * 40.0) + 0.3 * ValueNoise(p * 160.0) + 0.2 * ValueNoise(p * 640.0);
}

// 入力位置を中心にしたガウス分布(円形になるよう縦横比を補正)
float SplatWeight(float2 uv)
{
	float2 p = (uv - g_splatPos) * float2(g_aspect, 1.0);

	return exp(-dot(p, p) / (g_splatRadius * g_splatRadius));
}

static const float INLET_TEXELS = 6.0;	// 入口の厚み(左端から何texelか)

// 左端の入口の重み：帯の中(縦)で1、左端から離れる(横)ほど薄れる
float StreamWeight(float2 uv)
{
	float dist = abs(uv.y - g_streamCenterY);
	float band = 1.0 - smoothstep(g_streamHalfWidth * 0.2, g_streamHalfWidth, dist);
	float zone = saturate(1.0 - uv.x / (g_texelSize.x * INLET_TEXELS));

	return band * zone;
}

// 画面全体は四辺とも開き(外は圧力0)、流れが自由に出入りする。床は下端だけが出口
float PressureAt(float2 uv)
{
	bool outside = any(uv < 0.0) || any(uv > 1.0);
	bool open = !g_floorMode || uv.y > 1.0;

	return (outside && open) ? 0.0 : g_tex0.Sample(g_smp, uv).x;
}

// お手本の流れの中心線。FluidSimulator::GuideYと値を合わせる
float GuideY(float x)
{
	return 0.38 + 0.22 * x
		+ 0.05 * sin(3.2 * x - 0.35 * g_time)
		+ 0.02 * sin(7.1 * x - 0.6 * g_time + 2.0);
}

// 中心線に沿う速度。中心ほど速くして墨を尾のように引き伸ばす(発散は0)
float2 GuideVelocity(float2 uv)
{
	float x = uv.x * g_aspect;
	float slope = 0.22
		+ 0.05 * 3.2 * cos(3.2 * x - 0.35 * g_time)
		+ 0.02 * 7.1 * cos(7.1 * x - 0.6 * g_time + 2.0);
	float n = (uv.y - GuideY(x)) / 0.25;

	return float2(1.0, slope) * g_streamSpeed * (0.45 + 0.55 * exp(-n * n));
}

// ゆるやかな水流のもとになる、ゆっくり動くノイズ(大きさの違う2枚を重ねる)
float AmbientPotential(float2 pA, float2 pB)
{
	return ValueNoise(pA) + 0.5 * ValueNoise(pB);
}

// 床モード全体に広がる流路ネットワークのスカラー場。
// 大きなノイズを細かなノイズでゆがめ、時間とともにゆっくり形を変える。
// y方向の緩やかな勾配を加えることで、全体として横方向へ流れやすくする。
float FloorFlowPotential(float2 p)
{
	float t = g_time;
	float2 slowOffset = float2(t * 0.012, -t * 0.009);
	float2 warpCoord = p * 0.34 + slowOffset;
	float2 warp = float2(
		ValueNoise(warpCoord + float2(11.3, 4.7)),
		ValueNoise(warpCoord + float2(27.1, 19.6))) - 0.5;
	float2 q = p + warp * 1.8;
	float2 drift = float2(t * 0.004, -t * 0.003);

	float broad = ValueNoise(q * 0.48 + drift);
	float middle = ValueNoise(q * 1.05 + drift * 1.7 + 13.7);
	float fine = ValueNoise(q * 2.15 - drift * 2.1 + 31.4);

	return 0.56 * broad + 0.30 * middle + 0.14 * fine + 0.12 * p.y;
}

// 床全体で使うノイズ場の座標。AmbientScaleはワールドの大きさに合わせたスケール。
float2 FloorFlowPosition(float2 uv)
{
	return uv * float2(g_aspect, 1.0) * g_ambientScale;
}

// 流路ネットワークが床の端で唐突に切れないよう、境界だけを少し薄くする。
float FloorFlowEdgeFade(float2 uv)
{
	return smoothstep(0.005, 0.055, uv.x)
		* (1.0 - smoothstep(0.945, 0.995, uv.x))
		* smoothstep(0.005, 0.055, uv.y)
		* (1.0 - smoothstep(0.945, 0.995, uv.y));
}

// スカラー場の等値線に沿う方向を求める。等値線は分岐・合流しながら床全体に広がる。
float2 FloorFlowDirection(float2 p, out float strength)
{
	const float e = 0.025;
	float px0 = FloorFlowPotential(p - float2(e, 0.0));
	float px1 = FloorFlowPotential(p + float2(e, 0.0));
	float py0 = FloorFlowPotential(p - float2(0.0, e));
	float py1 = FloorFlowPotential(p + float2(0.0, e));
	float2 gradient = float2(px1 - px0, py1 - py0) / (2.0 * e);
	float gradientLength = length(gradient);

	strength = saturate(gradientLength * 2.8);
	return (gradientLength > 0.0001)
		? float2(gradient.y, -gradient.x) / gradientLength
		: float2(1.0, 0.0);
}

// スカラー場の等値線を複数段使い、一本ではなく連続した流路の網目を作る。
float FloorFlowDensityMask(float2 p)
{
	float potential = FloorFlowPotential(p);
	float contour = frac(potential * 5.2 + 0.5);
	float distanceToContour = abs(contour - 0.5);
	float core = 1.0 - smoothstep(0.055, 0.14, distanceToContour);
	float shoulder = 1.0 - smoothstep(0.14, 0.23, distanceToContour);
	return saturate(core * 0.82 + shoulder * 0.18);
}

// 既定のブレンドがAlphaなので、出力のwは常に1にする
float4 main(VSOutput In) : SV_Target0
{
	float2 uv = In.UV;

	// 隣のテクセルへのオフセット(格子間隔=1テクセル)
	float2 dx = float2(g_texelSize.x, 0.0);
	float2 dy = float2(0.0, g_texelSize.y);

	if (g_pass == PASS_ADVECT)
	{
		// 速度(texel/秒)で逆向きにたどり、その位置の値(t1)を取る
		float2 vel = g_tex0.Sample(g_smp, uv).xy;
		float2 prevUV = uv - vel * g_dt * g_texelSize;

		float3 value = g_tex1.Sample(g_smp, prevUV).xyz;

		// 濃度だけ、濃いほど消えやすくする(速度の移流ではg_dissipationGainが0)
		float rate = g_dissipation + g_dissipationGain * value.x * value.x;

		if (g_clearOutside && (any(prevUV < 0.0) || any(prevUV > 1.0))) { value = 0.0; }

		return float4(value * exp(-rate * g_dt), 1.0);
	}

	if (g_pass == PASS_SPLAT_VELOCITY)
	{
		float3 base = g_tex0.Sample(g_smp, uv).xyz;

		return float4(base + g_splatValue * SplatWeight(uv), 1.0);
	}

	if (g_pass == PASS_FLOOR_STREAM_VELOCITY)
	{
		float2 p = FloorFlowPosition(uv);
		float flowStrength;
		float2 direction = FloorFlowDirection(p, flowStrength);
		float edgeFade = FloorFlowEdgeFade(uv);
		float2 base = g_tex0.Sample(g_smp, uv).xy;

		// ノイズ場の等値線に沿う方向へ床全体を流す。局所的な勾配で速さをゆるく変える。
		float2 flow = direction * (g_streamSpeed * g_dissipation * g_dt * flowStrength * edgeFade);
		return float4(base + flow, 0.0, 1.0);
	}

	if (g_pass == PASS_FLOOR_STREAM_DENSITY)
	{
		float2 p = FloorFlowPosition(uv);
		float densityWeight = FloorFlowDensityMask(p) * FloorFlowEdgeFade(uv);
		float base = g_tex0.Sample(g_smp, uv).x;
		float amount = saturate(g_splatValue.x * densityWeight);

		// 等値線に沿って墨を連続供給。ノイズ場がゆっくり変形するため、流路も少しずつ組み替わる。
		return float4(base + (1.0 - base) * amount, 0.0, 0.0, 1.0);
	}

	if (g_pass == PASS_DIVERGENCE)
	{
		// t0 = 速度。中心差分で湧き出し量を求める(Yは下が正)
		float vL = g_tex0.Sample(g_smp, uv - dx).x;
		float vR = g_tex0.Sample(g_smp, uv + dx).x;
		float vU = g_tex0.Sample(g_smp, uv - dy).y;
		float vD = g_tex0.Sample(g_smp, uv + dy).y;

		return float4(0.5 * ((vR - vL) + (vD - vU)), 0.0, 0.0, 1.0);
	}

	if (g_pass == PASS_JACOBI)
	{
		// t0 = 圧力、t1 = 発散。隣の平均から発散を引いて反復する
		float pL = PressureAt(uv - dx);
		float pR = PressureAt(uv + dx);
		float pU = PressureAt(uv - dy);
		float pD = PressureAt(uv + dy);
		float div = g_tex1.Sample(g_smp, uv).x;

		return float4((pL + pR + pU + pD - div) * 0.25, 0.0, 0.0, 1.0);
	}

	if (g_pass == PASS_GRADIENT)
	{
		// t0 = 圧力、t1 = 速度。圧力の勾配を引いて発散を取り除く
		float pL = PressureAt(uv - dx);
		float pR = PressureAt(uv + dx);
		float pU = PressureAt(uv - dy);
		float pD = PressureAt(uv + dy);

		float2 vel = g_tex1.Sample(g_smp, uv).xy - 0.5 * float2(pR - pL, pD - pU);

		// 床は左・右・上の端を壁にする(壁を貫く向きの速度を0にする)
		if (g_floorMode)
		{
			if (uv.x < g_texelSize.x || uv.x > 1.0 - g_texelSize.x) { vel.x = 0.0; }
			if (uv.y < g_texelSize.y) { vel.y = 0.0; }
		}

		return float4(vel, 0.0, 1.0);
	}

	if (g_pass == PASS_CURL)
	{
		// t0 = 速度。回転の強さ(渦度)を中心差分で求める
		float vL = g_tex0.Sample(g_smp, uv - dx).y;
		float vR = g_tex0.Sample(g_smp, uv + dx).y;
		float uU = g_tex0.Sample(g_smp, uv - dy).x;
		float uD = g_tex0.Sample(g_smp, uv + dy).x;

		return float4(0.5 * ((vR - vL) - (uD - uU)), 0.0, 0.0, 1.0);
	}

	if (g_pass == PASS_VORTICITY_FORCE)
	{
		// t0 = 渦度、t1 = 速度。渦度の大きさの勾配(渦の中心向き)と直交する力を足す
		float c  = g_tex0.Sample(g_smp, uv).x;
		float wL = abs(g_tex0.Sample(g_smp, uv - dx).x);
		float wR = abs(g_tex0.Sample(g_smp, uv + dx).x);
		float wU = abs(g_tex0.Sample(g_smp, uv - dy).x);
		float wD = abs(g_tex0.Sample(g_smp, uv + dy).x);

		float2 grad = 0.5 * float2(wR - wL, wD - wU);
		float2 n = grad / max(length(grad), 1e-5);

		float2 vel = g_tex1.Sample(g_smp, uv).xy + g_vorticity * c * float2(n.y, -n.x) * g_dt;

		return float4(vel, 0.0, 1.0);
	}

	if (g_pass == PASS_DIFFUSE)
	{
		// t0 = 濃度。隣4マスの平均へ近づける(陽解法が発散しない上限で打ち切る)
		float c = g_tex0.Sample(g_smp, uv).x;
		float sum = g_tex0.Sample(g_smp, uv - dx).x + g_tex0.Sample(g_smp, uv + dx).x
				  + g_tex0.Sample(g_smp, uv - dy).x + g_tex0.Sample(g_smp, uv + dy).x;
		float a = min(g_diffusion * g_dt, 0.25);

		return float4(c + a * (sum - 4.0 * c), 0.0, 0.0, 1.0);
	}

	if (g_pass == PASS_DISPLAY)
	{
		// t0 = 濃度。左端の入口を隠して読み、縁はゆるく歪めてにじませる
		float2 p = uv * float2(g_aspect, 1.0);
		float2 warp = float2(ValueNoise(p * 35.0), ValueNoise(p * 35.0 + 37.0)) - 0.5;
		float2 simUV = float2(lerp(g_inletCrop, 1.0, uv.x), uv.y);
		float d = g_tex0.Sample(g_smp, simUV + warp * 0.004).x;

		float grain = PaperNoise(uv);

		// 淡墨・中墨・濃墨の3層を、重なりを持たせてなめらかにつなぐ
		float tone = 0.30 * smoothstep(0.01, 0.20, d)
				   + 0.30 * smoothstep(0.15, 0.55, d)
				   + 0.32 * smoothstep(0.40, 0.95, d);

		// 紙の目は薄い墨にだけ出す
		tone = saturate(tone * (1.0 + (ValueNoise(p * 60.0) - 0.5) * 0.3 * (1.0 - tone)));

		float3 paper = PAPER_COLOR * (1.0 + (grain - 0.5) * PAPER_GRAIN);

		return float4(lerp(paper, INK_COLOR, tone), 1.0);
	}

	if (g_pass == PASS_COVERAGE)
	{
		// t0 = 濃度。出力1マスが担当するブロックについて、墨が見える割合を平均する
		int2 p = int2(In.Pos.xy);
		uint width, height;
		g_tex0.GetDimensions(width, height);
		int2 srcSize = int2(width, height);
		int2 b0 = (p * srcSize) / int2(g_dstSize);
		int2 b1 = ((p + 1) * srcSize) / int2(g_dstSize);

		float sum = 0.0;

		for (int y = b0.y; y < b1.y; ++y)
		{
			for (int x = b0.x; x < b1.x; ++x)
			{
				sum += smoothstep(0.1, 0.5, g_tex0.Load(int3(x, y, 0)).x);
			}
		}

		return float4(sum / max((b1.x - b0.x) * (b1.y - b0.y), 1), 0.0, 0.0, 1.0);
	}

	if (g_pass == PASS_EMIT_DENSITY)
	{
		// t0 = 濃度。入口の帯の中を、ストリームの濃度へ近づける
		// 帯を濃淡の筋に分けて注ぐ
		float y = uv.y + 0.03 * (ValueNoise(float2(uv.y * 8.0, g_time * 0.5)) - 0.5);
		float n = 0.65 * ValueNoise(float2(y * 20.0, g_time * 0.4))
				+ 0.35 * ValueNoise(float2(y * 55.0, g_time * 0.9));
		float ink = g_streamDensity * smoothstep(0.15, 0.7, n);
		float d = lerp(g_tex0.Sample(g_smp, uv).x, ink, StreamWeight(uv));

		return float4(d, 0.0, 0.0, 1.0);
	}

	if (g_pass == PASS_BUOYANCY)
	{
		// t0 = 速度、t1 = 濃度。濃度に比例した力で下へ引かれる(Yは下が正)
		float2 vel = g_tex0.Sample(g_smp, uv).xy;
		vel.y += g_gravity * g_tex1.Sample(g_smp, uv).x * g_dt;

		return float4(vel, 0.0, 1.0);
	}

	if (g_pass == PASS_AMBIENT)
	{
		// t0 = 速度。ゆっくり変化する、渦状(発散のない)の弱い流れを足す
		float2 p = uv * float2(g_aspect, 1.0) * g_ambientScale;
		float2 pA = p + float2(0.05, 0.03) * g_time;
		float2 pB = p * 2.1 + float2(-0.04, 0.06) * g_time + 17.3;

		float e = 0.05;
		float2 ex = float2(e, 0.0);
		float2 ey = float2(0.0, e);

		// ノイズの勾配を90度回すと、湧き出しも吸い込みもない渦状の力になる
		float dpx = AmbientPotential(pA + ex, pB + ex * 2.1) - AmbientPotential(pA - ex, pB - ex * 2.1);
		float dpy = AmbientPotential(pA + ey, pB + ey * 2.1) - AmbientPotential(pA - ey, pB - ey * 2.1);
		float2 force = float2(dpy, -dpx) / (2.0 * e) * g_ambient;

		float2 vel = g_tex0.Sample(g_smp, uv).xy + force * g_dt;

		// 画面全体は、お手本の流れへ弱く引き寄せる(上書きしないので渦や乱れは残る)
		if (!g_floorMode) { vel = lerp(vel, GuideVelocity(uv), saturate(0.8 * g_dt)); }

		return float4(vel, 0.0, 1.0);
	}

	// PASS_SPLAT_DENSITY：重ねるほど濃くなるが1は超えない
	float base = g_tex0.Sample(g_smp, uv).x;
	float amount = saturate(g_splatValue.x * SplatWeight(uv));

	return float4(base + (1.0 - base) * amount, 0.0, 0.0, 1.0);
}
