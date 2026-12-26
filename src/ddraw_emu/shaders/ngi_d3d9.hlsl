// Шейдеры Direct3D 9 для композитинга и аппаратного 3D-рендеринга Parkan.
// Компилируются с помощью fxc.exe в C-заголовок ngi_d3d9_shaders.h (без зависимости от d3dx9).

sampler2D s_tex0 : register(s0); // основная 8-битная (L8) или 32-битная текстура
sampler2D s_pal  : register(s1); // палитра 256x1 (A8R8G8B8)
sampler2D s_fade : register(s2); // таблица затенения 256 x num_levels (L8)

float4 c_ps_fade  : register(c0); // x = (float)(num_levels - 1), y = 1.0f / (float)num_levels
float4 c_ps_tint  : register(c1); // rgb = множитель цвета, a = альфа для .ALF
float4 c_ps_gamma : register(c2); // x = 1.0f / gamma (1.0 = без изменений)

struct VS_QUAD_IN {
    float4 pos : POSITION;
    float2 uv  : TEXCOORD0;
};

struct VS_QUAD_OUT {
    float4 pos : POSITION;
    float2 uv  : TEXCOORD0;
};

VS_QUAD_OUT VS_Quad(VS_QUAD_IN inp)
{
    VS_QUAD_OUT o;
    o.pos = inp.pos;
    o.uv  = inp.uv;
    return o;
}

float4 PS_QuadOpaque(VS_QUAD_OUT inp) : COLOR0
{
    float3 c = tex2D(s_tex0, inp.uv).rgb;
    return float4(c, 1.0f);
}

float4 PS_QuadOpaqueGamma(VS_QUAD_OUT inp) : COLOR0
{
    float3 c = saturate(tex2D(s_tex0, inp.uv).rgb);
    float3 g = pow(max(c, 1e-6f), c_ps_gamma.x);
    c = (c > 0.0f) ? g : 0.0f;
    return float4(c, 1.0f);
}

float4 PS_QuadAlpha(VS_QUAD_OUT inp) : COLOR0
{
    return tex2D(s_tex0, inp.uv);
}

struct VS_3D_IN {
    float4 pos   : POSITION;
    float2 uv    : TEXCOORD0;
    float  shade : TEXCOORD1;
    float4 color : COLOR0;
};

struct VS_3D_OUT {
    float4 pos   : POSITION;
    float2 uv    : TEXCOORD0;
    float  shade : TEXCOORD1;
    float4 color : COLOR0;
};

VS_3D_OUT VS_World3D(VS_3D_IN inp)
{
    VS_3D_OUT o;
    o.pos   = inp.pos;
    o.uv    = inp.uv;
    o.shade = inp.shade;
    o.color = inp.color;
    return o;
}

float4 lookup_palette(float idx_norm)
{
    float pal_u = idx_norm * (255.0f / 256.0f) + (0.5f / 256.0f);
    return tex2D(s_pal, float2(pal_u, 0.5f));
}

float4 shade_palette(float idx_norm, float shade)
{
    float fade_u = idx_norm * (255.0f / 256.0f) + (0.5f / 256.0f);
    float row    = floor(saturate(shade) * c_ps_fade.x + 0.5f);
    float fade_v = (row + 0.5f) * c_ps_fade.y;
    float shaded = tex2D(s_fade, float2(fade_u, fade_v)).r;
    return lookup_palette(shaded);
}

float4 PS_PalettedLit(VS_3D_OUT inp) : COLOR0
{
    float idx = tex2D(s_tex0, inp.uv).r;
    return float4(shade_palette(idx, inp.shade).rgb, 1.0f);
}

float4 PS_PalettedLitKey0(VS_3D_OUT inp) : COLOR0
{
    float idx = tex2D(s_tex0, inp.uv).r;
    clip(idx - (0.5f / 255.0f));
    return float4(shade_palette(idx, inp.shade).rgb, 1.0f);
}

float4 PS_PalettedUnlit(VS_3D_OUT inp) : COLOR0
{
    float idx = tex2D(s_tex0, inp.uv).r;
    return float4(lookup_palette(idx).rgb, 1.0f);
}

float4 PS_PalettedUnlitKey0(VS_3D_OUT inp) : COLOR0
{
    float idx = tex2D(s_tex0, inp.uv).r;
    clip(idx - (0.5f / 255.0f));
    return float4(lookup_palette(idx).rgb, 1.0f);
}

float4 PS_PalettedAlf(VS_3D_OUT inp) : COLOR0
{
    float idx = tex2D(s_tex0, inp.uv).r;
    float u   = idx * (255.0f / 256.0f) + (0.5f / 256.0f);
    return tex2D(s_fade, float2(u, 0.5f));
}

float4 PS_PalettedAlfKey0(VS_3D_OUT inp) : COLOR0
{
    float idx = tex2D(s_tex0, inp.uv).r;
    clip(idx - (0.5f / 255.0f));
    float u   = idx * (255.0f / 256.0f) + (0.5f / 256.0f);
    return tex2D(s_fade, float2(u, 0.5f));
}

float4 PS_FlatColor(VS_3D_OUT inp) : COLOR0
{
    return inp.color;
}
